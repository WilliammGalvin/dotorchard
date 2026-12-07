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
  auto doc = parse_document(tokens);
  if (!doc)
    return std::unexpected(single(std::move(doc.error())));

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

  case schema_directive_kind::custom: {
    const schema_directive directive = doc->directive;
    if (directive.tag == "contained")
      return std::unexpected(single(make_error(
          diag_code::unresolved_directive, directive.span,
          "@contained is no longer supported; move the embedded schema to a "
          ".schema.orchard file")));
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
            "('@schema', '@no-schema', or a host-defined "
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
