#include <orchard/dot/pipeline.hpp>
#include <orchard/dot/schema/schema.hpp>
#include <orchard/dot/schema/validator.hpp>
#include <orchard/dot/syntax/directive.hpp>
#include <orchard/dot/syntax/lexer.hpp>
#include <orchard/dot/syntax/parser.hpp>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>

#include "schema/schema_syntax.hpp"

namespace orchard::dot {

namespace {

using token_list = lexer::token_list;

// Wraps a single diagnostic into the diagnostics vector used by the pipeline.
diagnostics single(diagnostic d) {
  diagnostics out;
  out.push_back(std::move(d));
  return out;
}

std::expected<value, diagnostics> apply_and_validate(value doc,
                                                      const schema &s) {
  apply_defaults(doc, s);

  auto errors = validate(doc, s);
  if (has_errors(errors))
    return std::unexpected(std::move(errors));

  return doc;
}

file_path sibling_schema_path(const file_path &document) {
  const file_path name = document.stem().string() + ".schema.orchard";
  const auto parent = document.parent_path();
  if (parent.empty())
    return name;

  return parent / name;
}

// Resolves an `@schema` path against a base directory. Absolute paths pass
// through; an empty base resolves against the working directory.
file_path resolve_schema_path(const file_path &base, const std::string &raw) {
  const file_path rel(raw);
  if (rel.is_absolute() || base.empty())
    return rel;

  return base / rel;
}

bool file_exists(const file_path &path) {
  std::error_code ec;
  return std::filesystem::exists(path, ec) && !ec;
}

// --- `@contained` extraction ---
//
// A self-contained document embeds its schema in declaration syntax
// (`name: type`), which the document parser does not accept. The embedded
// block is therefore extracted at the token level: the tokens inside the
// top-level `schema { ... }` entry go to the schema parser, and the
// remaining tokens go to the document parser. Token spans still point into
// the same source file, so diagnostics keep working.

// Finds the index of the `}` matching tokens[open] (which must be `{`).
// Bracket tokens are counted together so values like `[{ ... }]` stay
// balanced; string contents are single tokens and never confuse the scan.
// Returns nullopt when unbalanced or unterminated.
std::optional<std::size_t> match_brace(const token_list &tokens,
                                       std::size_t open) {
  int depth = 0;
  for (std::size_t i = open; i < tokens.size(); ++i) {
    const auto type = tokens[i].type;
    if (type == token_type::left_brace || type == token_type::left_bracket) {
      ++depth;
      continue;
    }

    if (type == token_type::right_brace ||
        type == token_type::right_bracket) {
      --depth;
      if (depth == 0)
        return i;

      if (depth < 0)
        return std::nullopt;

      continue;
    }

    if (type == token_type::eof)
      return std::nullopt;
  }

  return std::nullopt;
}

// Given the index of `=` in a top-level `key = value;` entry, returns the
// index one past the terminating `;`. Returns nullopt on malformed input;
// the caller falls back to the real parser for a precise diagnostic.
std::optional<std::size_t>
skip_assigned_value(const token_list &tokens, std::size_t eq) {
  int depth = 0;
  for (std::size_t i = eq + 1; i < tokens.size(); ++i) {
    const auto type = tokens[i].type;
    if (type == token_type::eof)
      return std::nullopt;

    if (type == token_type::left_brace || type == token_type::left_bracket) {
      ++depth;
      continue;
    }

    if (type == token_type::right_brace ||
        type == token_type::right_bracket) {
      if (depth == 0)
        return std::nullopt;

      --depth;
      continue;
    }

    if (type == token_type::semi_colon && depth == 0)
      return i + 1;
  }

  return std::nullopt;
}

struct schema_block {
  std::size_t begin; // index of the `schema` identifier
  std::size_t open;  // index of the entry's `{`
  std::size_t close; // index of the matching `}`
  std::size_t end;   // one past the entry (past `;` for the `=` form)
};

// Locates the top-level embedded-schema entry (`schema { ... }`, or the
// equivalent `schema = { ... };`). Only braced entries count: a data field
// such as `schema = "x";` is ordinary document content. Returns nullopt
// when there is no such entry or the content is malformed (the caller then
// parses the whole stream so the real syntax error is reported).
std::optional<schema_block> find_schema_block(const token_list &tokens) {
  if (tokens.empty())
    return std::nullopt;

  std::size_t i = 0;
  if (tokens[0].type == token_type::directive_schema ||
      tokens[0].type == token_type::directive_no_schema ||
      tokens[0].type == token_type::directive_contained)
    i = 1;

  const std::size_t n = tokens.size();
  while (i < n) {
    if (tokens[i].type == token_type::eof)
      return std::nullopt;

    if (tokens[i].type != token_type::identifier)
      return std::nullopt;

    const bool is_schema = tokens[i].content == "schema";
    if (i + 1 >= n)
      return std::nullopt;

    if (tokens[i + 1].type == token_type::left_brace) {
      auto close = match_brace(tokens, i + 1);
      if (!close)
        return std::nullopt;

      if (is_schema)
        return schema_block{i, i + 1, *close, *close + 1};

      i = *close + 1;
      continue;
    }

    if (tokens[i + 1].type == token_type::equals) {
      if (is_schema && i + 2 < n &&
          tokens[i + 2].type == token_type::left_brace) {
        auto close = match_brace(tokens, i + 2);
        if (!close || *close + 1 >= n ||
            tokens[*close + 1].type != token_type::semi_colon)
          return std::nullopt;

        return schema_block{i, i + 2, *close, *close + 2};
      }

      auto end = skip_assigned_value(tokens, i + 1);
      if (!end)
        return std::nullopt;

      i = *end;
      continue;
    }

    return std::nullopt;
  }

  return std::nullopt;
}

std::expected<schema, diagnostics>
load_contained_schema(const token_list &tokens, const schema_block &block) {
  token_list inner;
  inner.reserve(block.close - block.open);
  for (std::size_t i = block.open + 1; i < block.close; ++i)
    inner.push_back(tokens[i]);

  inner.push_back(tokens.back()); // eof

  auto parsed = detail::parse_schema_value(inner);
  if (!parsed)
    return std::unexpected(single(std::move(parsed.error())));

  return detail::build_schema_from_value(std::move(*parsed));
}

token_list strip_block(const token_list &tokens, const schema_block &block) {
  token_list out;
  out.reserve(tokens.size() - (block.end - block.begin));
  for (std::size_t i = 0; i < block.begin; ++i)
    out.push_back(tokens[i]);

  for (std::size_t i = block.end; i < tokens.size(); ++i)
    out.push_back(tokens[i]);

  return out;
}

// Shared core for both load overloads. `base` is the directory `@schema`
// paths resolve against (empty for string loads: the working directory).
// `document` is the document path passed to a custom directive resolver
// (empty for string loads). `sibling` is the fallback schema path when
// there is no directive, or nullopt when the sibling default is unavailable
// (string loads). `resolve_custom` is null when the caller supplied no
// custom-tag resolver.
std::expected<loaded_document, diagnostics>
resolve(source_map &map, token_list tokens, const file_path &base,
        const file_path &document, std::optional<file_path> sibling,
        const std::string &display,
        const custom_directive_resolver *resolve_custom) {
  const bool contained = !tokens.empty() &&
                         tokens[0].type == token_type::directive_contained;
  if (contained) {
    if (auto block = find_schema_block(tokens)) {
      auto embedded = load_contained_schema(tokens, *block);
      if (!embedded)
        return std::unexpected(std::move(embedded.error()));

      auto rest = parse_document(strip_block(tokens, *block));
      if (!rest)
        return std::unexpected(single(std::move(rest.error())));

      auto validated = apply_and_validate(std::move(rest->root), *embedded);
      if (!validated)
        return std::unexpected(std::move(validated.error()));

      schema_directive contained_directive;
      contained_directive.kind = schema_directive_kind::contained;
      contained_directive.span = tokens[0].span;
      return loaded_document{contents{std::move(*validated)},
                             {},
                             std::move(contained_directive)};
    }
    // No extractable block: parse the whole stream so a malformed document
    // reports its real syntax error below.
  }

  auto doc = parse_document(tokens);
  if (!doc)
    return std::unexpected(single(std::move(doc.error())));

  if (contained) {
    // The document parsed cleanly, so the block is simply absent.
    return std::unexpected(single(
        make_error(diag_code::missing_schema, doc->directive.span,
                   "document uses '@contained' but has no top-level "
                   "'schema { ... }' block")));
  }

  switch (doc->directive.kind) {
  case schema_directive_kind::no_schema:
    return loaded_document{contents{std::move(doc->root)},
                           {},
                           std::move(doc->directive)};

  case schema_directive_kind::schema_path: {
    const schema_directive directive = doc->directive;
    const file_path schema_path =
        resolve_schema_path(base, directive.path);
    auto loaded = load_schema(map, schema_path);
    if (!loaded)
      return std::unexpected(std::move(loaded.error()));

    auto validated = apply_and_validate(std::move(doc->root), *loaded);
    if (!validated)
      return std::unexpected(std::move(validated.error()));

    diagnostics warnings;
    if (sibling &&
        schema_path.lexically_normal() == sibling->lexically_normal())
      warnings.push_back(make_warning(
          diag_code::redundant_directive, directive.span,
          "@schema points at '" + schema_path.string() +
              "', which is the sibling schema the loader would find without "
              "a directive; remove the directive"));

    return loaded_document{contents{std::move(*validated)},
                             std::move(warnings),
                             std::move(directive)};
  }

  case schema_directive_kind::contained:
    // Handled above; unreachable.
    return loaded_document{contents{std::move(doc->root)},
                           {},
                           schema_directive{
                               schema_directive_kind::contained, {}, {},
                               tokens.empty() ? no_span : tokens[0].span}};

  case schema_directive_kind::custom: {
    const schema_directive directive = doc->directive;
    if (!resolve_custom || !*resolve_custom)
      return std::unexpected(single(make_error(
          diag_code::unresolved_directive, directive.span,
          "custom directive '@" + directive.tag +
              "' requires a host resolver; use the load() overload that "
              "accepts a custom_directive_resolver")));

    auto resolved = (*resolve_custom)(directive.tag, document);
    if (!resolved)
      return std::unexpected(std::move(resolved.error()));
    if (!*resolved)
      return std::unexpected(single(make_error(
          diag_code::unresolved_directive, directive.span,
          "host resolver did not resolve custom directive '@" +
              directive.tag + "'")));

    auto validated = apply_and_validate(std::move(doc->root), **resolved);
    if (!validated)
      return std::unexpected(std::move(validated.error()));

    return loaded_document{contents{std::move(*validated)},
                           {},
                           std::move(directive)};
  }

  case schema_directive_kind::none:
    break;
  }

  if (!sibling) {
    return std::unexpected(single(make_error(
        diag_code::missing_schema, no_span,
        "no schema found for document '" + display +
            "': string loads have no sibling default, so a directive "
            "('@schema', '@contained', '@no-schema', or a host-defined "
            "'@tag') is required")));
  }

  if (!file_exists(*sibling)) {
    return std::unexpected(single(make_error(
        diag_code::missing_schema, no_span,
        "no schema found for document '" + display +
            "': sibling '" + sibling->string() + "' does not exist")));
  }

  auto loaded = load_schema(map, *sibling);
  if (!loaded)
    return std::unexpected(std::move(loaded.error()));

  auto validated = apply_and_validate(std::move(doc->root), *loaded);
  if (!validated)
    return std::unexpected(std::move(validated.error()));

  return loaded_document{contents{std::move(*validated)},
                         {},
                         std::move(doc->directive)};
}

} // namespace

namespace {

std::expected<loaded_document, diagnostics>
load_file_impl(source_map &map, const file_path &document,
               const custom_directive_resolver *resolve_custom) {
  if (!is_orchard_path(document))
    return std::unexpected(
        single(make_io_error(document, io_error::not_orchard_file)));

  auto id = map.add_file(document);
  if (!id)
    return std::unexpected(single(make_io_error(document, id.error())));

  const auto &file = map.get(*id);
  auto tokens = lexer(file.text(), *id).lex();
  if (!tokens)
    return std::unexpected(single(std::move(tokens.error())));

  return resolve(map, std::move(*tokens), document.parent_path(), document,
                 sibling_schema_path(document), document.string(),
                 resolve_custom);
}

std::expected<loaded_document, diagnostics>
load_string_impl(source_map &map, std::string name, std::string text,
                 const custom_directive_resolver *resolve_custom) {
  const std::string display = name;
  auto id = map.add(std::move(name), std::move(text));
  if (!id)
    return std::unexpected(single(make_io_error(display, id.error())));

  const auto &file = map.get(*id);
  auto tokens = lexer(file.text(), *id).lex();
  if (!tokens)
    return std::unexpected(single(std::move(tokens.error())));

  return resolve(map, std::move(*tokens), file_path{}, file_path{},
                 std::nullopt, display, resolve_custom);
}

} // namespace

std::expected<loaded_document, diagnostics> load(source_map &map,
                                            const file_path &document) {
  return load_file_impl(map, document, nullptr);
}

std::expected<loaded_document, diagnostics>
load(source_map &map, const file_path &document,
     const custom_directive_resolver &resolve_custom) {
  return load_file_impl(map, document, &resolve_custom);
}

std::expected<loaded_document, diagnostics> load(source_map &map, std::string name,
                                            std::string text) {
  return load_string_impl(map, std::move(name), std::move(text), nullptr);
}

std::expected<loaded_document, diagnostics>
load(source_map &map, std::string name, std::string text,
     const custom_directive_resolver &resolve_custom) {
  return load_string_impl(map, std::move(name), std::move(text),
                          &resolve_custom);
}

} // namespace orchard::dot
