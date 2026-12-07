#include "schema/schema_syntax.hpp"

#include "syntax/parser_base.hpp"

#include <orchard/dot/schema/schema.hpp>
#include <span>
#include <string>
#include <utility>

namespace orchard::dot::detail {

namespace {

class schema_parser : public parser_base {
public:
  explicit schema_parser(std::span<const token> tokens) : parser_base(tokens) {}

  std::expected<parsed_schema, diagnostic> parse_file() {
    member_block top;
    std::vector<schema_import> imports;
    if (auto res = _parse_top(top, imports); !res)
      return std::unexpected(std::move(res.error()));

    table root = std::move(top.nested);
    for (auto &member : top.constraints) {
      if (auto res = _insert_entry(root, std::string(member.key),
                                   std::move(member.val), member.key_span);
          !res)
        return std::unexpected(std::move(res.error()));
    }

    const auto span = _join(_tokens.front().span, _tokens.back().span);
    parsed_schema out;
    out.root = value(std::move(root)).with_span(span);
    out.imports = std::move(imports);
    return out;
  }

protected:
  // Inline table values (such as `default = { a = 1; }`) keep the document
  // entry syntax. Schema member blocks are parsed by _parse_member_block.
  status _parse_block_entries(table &out, const token *open) override {
    return _parse_document_entries(out, open);
  }

private:
  struct member_block {
    table nested;
    table constraints;
    source_span span{};
  };

  // Top level of a schema file: flat field declarations, file-level
  // constraints (`allow_unknown`), top-level `pub` markers, and `@import`
  // statements. There is no `fields` wrapper.
  status _parse_top(member_block &top, std::vector<schema_import> &imports) {
    while (!_at(token_type::eof)) {
      if (_is_directive(_curr().type)) {
        if (_curr().type == token_type::directive_custom &&
            _curr().content == "@import") {
          if (auto res = _parse_import(imports); !res)
            return res;
          continue;
        }

        if (_is_declaration_directive(_curr(), "@type")) {
          if (auto res = _parse_alias(top.nested, false, no_span); !res)
            return res;
          continue;
        }

        if (_is_declaration_directive(_curr(), "@enum")) {
          if (auto res = _parse_enum(top.nested, false, no_span); !res)
            return res;
          continue;
        }

        return std::unexpected(make_error(
            diag_code::directive_in_schema, _curr().span,
            "schema files never take directives; '" +
                std::string(_curr().content) +
                "' is document-only (did you mean '@import'?)"));
      }

      if (!_at(token_type::identifier))
        return _fail_here(diag_code::unexpected_token,
                          "'@import', '@type', '@enum', 'pub', or a field "
                          "declaration");

      const token key_token = _take();

      if (key_token.content == "fields" && _at(token_type::left_brace))
        return std::unexpected(make_error(
            diag_code::invalid_schema, key_token.span,
            "the 'fields' wrapper is no longer supported; declare fields at "
            "the top level of the schema file"));

      if (key_token.content == "pub") {
        if (_at(token_type::identifier)) {
          const token name_token = _take();
          if (!_at(token_type::colon))
            return _fail_here(diag_code::invalid_schema,
                              "':' after field name");
          if (auto res = _parse_decl(top.nested, name_token, true); !res)
            return res;
          if (auto *defined = top.nested.get(name_token.content)) {
            if (auto *definition = defined->as_table())
              definition->set("pub", value(true).with_span(key_token.span));
          }
          continue;
        }

        if (_is_directive(_curr().type)) {
          if (_curr().content == "@import")
            return std::unexpected(make_error(
                diag_code::invalid_schema, _curr().span,
                "'pub @import' is not allowed; imports are always "
                "file-local"));

          if (_is_declaration_directive(_curr(), "@type")) {
            if (auto res = _parse_alias(top.nested, true, key_token.span); !res)
              return res;
            continue;
          }

          if (_is_declaration_directive(_curr(), "@enum")) {
            if (auto res = _parse_enum(top.nested, true, key_token.span); !res)
              return res;
            continue;
          }
        }
      }

      if (_at(token_type::colon)) {
        if (auto res = _parse_decl(top.nested, key_token, true); !res)
          return res;
        continue;
      }

      if (_at(token_type::equals)) {
        _take();

        // The legacy `type` / `required` keys are declared with `:` now;
        // fail loudly instead of silently changing the field.
        if (key_token.content == "type" || key_token.content == "required")
          return std::unexpected(make_error(
              diag_code::invalid_schema, key_token.span,
              "'" + std::string(key_token.content) +
                  "' is declared with 'name: type', not as a key"));

        auto v = _parse_value();
        if (!v)
          return std::unexpected(std::move(v.error()));

        if (!_at(token_type::semi_colon))
          return _fail_after_prev(diag_code::expected_semicolon,
                                  "expected ';' after value");

        _take();

        std::string key{key_token.content};
        if (auto res = _insert_entry(top.constraints, std::move(key),
                                     std::move(*v), key_token.span);
            !res)
          return res;
        continue;
      }

      return _fail_here(diag_code::unexpected_token,
                        "':' or '=' after field name");
    }

    return {};
  }

  static bool _is_declaration_directive(const token &tok,
                                        std::string_view word) {
    return tok.type == token_type::directive_custom && tok.content == word;
  }

  // Top-level declarations share one namespace. A collision is an
  // `invalid_schema` error that points back at the existing declaration,
  // rather than a raw duplicate-key parse error.
  status _insert_declaration(table &out, std::string key, value val,
                             source_span key_span) {
    std::string label{key};
    auto [where, inserted] =
        out.insert(entry{std::move(key), std::move(val), key_span});
    if (!inserted) {
      return std::unexpected(
          make_error(diag_code::invalid_schema, key_span,
                     "'" + label + "' is already declared in this schema")
              .with_note(where->key_span, "already declared here"));
    }

    return {};
  }

  static void _mark_pub(table &nested, const token &name_token,
                        source_span pub_span) {
    if (auto *defined = nested.get(name_token.content)) {
      if (auto *definition = defined->as_table())
        definition->set("pub", value(true).with_span(pub_span));
    }
  }

  static std::unexpected<diagnostic>
  _alias_optional_error(source_span span) {
    return std::unexpected(make_error(
        diag_code::invalid_schema, span,
        "'@type' declarations are not optional; mark the field optional at "
        "the use site ('name: type?')"));
  }

  // `@type NAME BASE [constraint-block] [;]`. BASE may name a builtin type
  // or another alias (resolved later); the block has the same shape as a
  // field's constraint block.
  status _parse_alias(table &nested, bool public_decl, source_span pub_span) {
    const token at = _take(); // '@type'

    if (!_at(token_type::identifier))
      return _fail_here(diag_code::invalid_schema,
                        "an alias name after '@type'");

    const token name_token = _take();
    if (parse_schema_type(name_token.content))
      return std::unexpected(make_error(
          diag_code::invalid_schema, name_token.span,
          "'" + std::string(name_token.content) +
              "' is a builtin type name and cannot be declared as an "
              "alias"));

    if (_at(token_type::question))
      return _alias_optional_error(_curr().span);

    if (!_at(token_type::identifier))
      return _fail_here(diag_code::invalid_schema,
                        "a base type after the alias name");

    const token base_token = _take();
    if (_at(token_type::question))
      return _alias_optional_error(_curr().span);

    table definition;
    definition.set("type", value(std::string(base_token.content))
                               .with_span(base_token.span));

    bool braced = false;
    if (_at(token_type::semi_colon)) {
      _take();
    } else if (_at(token_type::left_brace)) {
      braced = true;
      const token open = _take();
      auto block = _parse_member_block(open);
      if (!block)
        return std::unexpected(std::move(block.error()));

      for (auto &member : block->constraints) {
        if (auto res = _insert_entry(definition, std::string(member.key),
                                     std::move(member.val), member.key_span);
            !res)
          return res;
      }

      if (!block->nested.empty()) {
        value nested_value(std::move(block->nested));
        nested_value.set_span(block->span);
        if (auto res = _insert_entry(definition, "fields",
                                     std::move(nested_value), open.span);
            !res)
          return res;
      }
    } else {
      return _fail_here(diag_code::invalid_schema,
                        "';' or '{' after the alias base type");
    }

    if (braced && _at(token_type::semi_colon))
      _take();

    definition.set(std::string(schema_alias_marker),
                   value(true).with_span(at.span));

    value definition_value(std::move(definition));
    definition_value.set_span(_join(at.span, _prev().span));

    if (auto res = _insert_declaration(
            nested, std::string(name_token.content),
            std::move(definition_value), name_token.span);
        !res)
      return res;

    if (public_decl)
      _mark_pub(nested, name_token, pub_span);

    return {};
  }

  // `@enum NAME { m1, m2, ... } [;]`. Members are identifiers; an enum
  // desugars to a `string` field restricted with `one_of`.
  status _parse_enum(table &nested, bool public_decl, source_span pub_span) {
    const token at = _take(); // '@enum'

    if (!_at(token_type::identifier))
      return _fail_here(diag_code::invalid_schema,
                        "an enum name after '@enum'");

    const token name_token = _take();
    if (parse_schema_type(name_token.content))
      return std::unexpected(make_error(
          diag_code::invalid_schema, name_token.span,
          "'" + std::string(name_token.content) +
              "' is a builtin type name and cannot be declared as an enum"));

    if (!_at(token_type::left_brace))
      return _fail_here(diag_code::invalid_schema, "'{' after the enum name");

    const token open = _take();
    value_list members;
    while (true) {
      if (_at(token_type::right_brace))
        break;

      if (_at(token_type::eof))
        return std::unexpected(
            make_error(diag_code::unexpected_token, _curr().span,
                       "expected '}', found end of file")
                .with_note(open.span, "unclosed '{' opened here"));

      if (!_at(token_type::identifier))
        return _fail_here(diag_code::invalid_schema,
                          "an enum member (identifier)");

      const token member = _take();
      if (member.content == "true" || member.content == "false")
        return std::unexpected(make_error(
            diag_code::invalid_schema, member.span,
            "enum member '" + std::string(member.content) +
                "' is a keyword and has no string spelling; use a 'one_of' "
                "constraint for values like that"));

      members.push_back(
          value(std::string(member.content)).with_span(member.span));

      if (_at(token_type::comma)) {
        _take();
        continue;
      }

      if (_at(token_type::right_brace))
        break;

      return _fail_here(diag_code::invalid_schema,
                        "',' or '}' in the enum member list");
    }

    const token close = _take();
    if (_at(token_type::semi_colon))
      _take();

    if (members.empty())
      return std::unexpected(make_error(
          diag_code::invalid_schema, _join(open.span, close.span),
          "enum '" + std::string(name_token.content) +
              "' must declare at least one member"));

    table definition;
    definition.set("type", value(std::string("string")).with_span(at.span));
    definition.set("one_of",
                   value(std::move(members)).with_span(_join(open.span,
                                                             close.span)));
    definition.set(std::string(schema_enum_marker),
                   value(true).with_span(at.span));

    value definition_value(std::move(definition));
    definition_value.set_span(_join(at.span, close.span));

    if (auto res = _insert_declaration(
            nested, std::string(name_token.content),
            std::move(definition_value), name_token.span);
        !res)
      return res;

    if (public_decl)
      _mark_pub(nested, name_token, pub_span);

    return {};
  }

  status _parse_import(std::vector<schema_import> &imports) {
    const token at = _take(); // '@import'
    schema_import import;

    if (_at(token_type::string_literal)) {
      const token path_token = _take();
      import.path = _decode_string_body(path_token.content.substr(
          1, path_token.content.size() - 2));
      import.path_span = path_token.span;

      if (!_at(token_type::semi_colon))
        return _fail_after_prev(diag_code::expected_semicolon,
                                "expected ';' after import path");
      _take();
    } else if (_at(token_type::left_brace)) {
      _take();
      while (true) {
        if (!_at(token_type::identifier))
          return _fail_here(diag_code::invalid_schema,
                            "a field, alias, or enum name in the import list");

        const token name_token = _take();
        import.names.emplace_back(name_token.content);
        import.name_spans.push_back(name_token.span);

        if (_at(token_type::comma)) {
          _take();
          continue;
        }

        if (_at(token_type::right_brace))
          break;

        return _fail_here(diag_code::invalid_schema,
                          "',' or '}' in the import list");
      }
      _take(); // '}'

      if (import.names.empty())
        return std::unexpected(make_error(
            diag_code::invalid_schema, at.span,
            "'@import {}' names no declarations; list at least one field, "
            "alias, or enum or drop the braces for a full import"));

      if (!_at(token_type::identifier) || _curr().content != "from")
        return _fail_here(diag_code::invalid_schema,
                          "'from' after the import list");

      _take(); // 'from'

      if (!_at(token_type::string_literal))
        return _fail_here(diag_code::invalid_schema,
                          "a schema path after 'from'");

      const token path_token = _take();
      import.path = _decode_string_body(path_token.content.substr(
          1, path_token.content.size() - 2));
      import.path_span = path_token.span;

      if (!_at(token_type::semi_colon))
        return _fail_after_prev(diag_code::expected_semicolon,
                                "expected ';' after import path");
      _take();
    } else {
      return _fail_here(diag_code::invalid_schema,
                        "a schema path or '{ ... } from' after '@import'");
    }

    import.span = _join(at.span, _prev().span);
    imports.push_back(std::move(import));
    return {};
  }

  std::expected<member_block, diagnostic>
  _parse_member_block(const token &open) {
    depth_guard guard(*this);
    if (auto depth = _check_depth(); !depth)
      return std::unexpected(std::move(depth.error()));

    member_block block;
    while (true) {
      if (_at(token_type::right_brace))
        break;

      if (_at(token_type::eof))
        return std::unexpected(
            make_error(diag_code::unexpected_token, _curr().span,
                       "expected '}', found end of file")
                .with_note(open.span, "unclosed '{' opened here"));

      if (auto res = _parse_member(block); !res)
        return std::unexpected(std::move(res.error()));
    }

    const token close = _take();
    block.span = _join(open.span, close.span);
    return block;
  }

  status _parse_member(member_block &block) {
    if (_is_directive(_curr().type)) {
      if (_curr().type == token_type::directive_custom &&
          _curr().content == "@import")
        return std::unexpected(make_error(
            diag_code::invalid_schema, _curr().span,
            "'@import' is only allowed at the top level of a schema file"));

      if (_is_declaration_directive(_curr(), "@type") ||
          _is_declaration_directive(_curr(), "@enum"))
        return std::unexpected(make_error(
            diag_code::invalid_schema, _curr().span,
            "'" + std::string(_curr().content) +
                "' is only allowed at the top level of a schema file"));

      return std::unexpected(make_error(
          diag_code::directive_in_schema, _curr().span,
          "schema files never take directives; '" +
              std::string(_curr().content) + "' is document-only"));
    }

    if (!_at(token_type::identifier))
      return _fail_here(diag_code::unexpected_token, "a field or key");

    const token key_token = _take();

    if (key_token.content == "pub" &&
        (_at(token_type::identifier) || _is_directive(_curr().type)))
      return std::unexpected(make_error(
          diag_code::invalid_schema, key_token.span,
          "'pub' is only allowed on top-level fields, aliases, and enums"));

    if (_at(token_type::colon))
      return _parse_decl(block.nested, key_token);

    if (_at(token_type::equals)) {
      _take();

      // The legacy `type` / `required` / `fields` keys are declared with
      // `:` now; fail loudly instead of silently changing the field.
      if (key_token.content == "type" || key_token.content == "required" ||
          key_token.content == "fields")
        return std::unexpected(make_error(
            diag_code::invalid_schema, key_token.span,
            "'" + std::string(key_token.content) +
                "' is declared with 'name: type', not as a key"));

      auto v = _parse_value();
      if (!v)
        return std::unexpected(std::move(v.error()));

      if (!_at(token_type::semi_colon))
        return _fail_after_prev(diag_code::expected_semicolon,
                                "expected ';' after value");

      _take();

      std::string key{key_token.content};
      return _insert_entry(block.constraints, std::move(key), std::move(*v),
                           key_token.span);
    }

    return _fail_here(diag_code::unexpected_token, "':' or '=' after key");
  }

  status _parse_decl(table &nested, const token &name_token,
                     bool top_level = false) {
    _take(); // ':'

    if (!_at(token_type::identifier))
      return _fail_here(diag_code::unexpected_token, "a type after ':'");

    // The type may be a builtin, an alias, or an enum; names are resolved
    // after imports are merged, so unknown names are reported by the
    // schema builder instead of here.
    const token type_token = _take();

    bool optional = false;
    if (_at(token_type::question)) {
      _take();
      optional = true;
    }

    table definition;
    definition.set("type", value(std::string(type_token.content))
                               .with_span(type_token.span));

    // A bare `name: type` is required; `?` marks the field optional.
    if (!optional)
      definition.set("required", value(true).with_span(name_token.span));

    bool braced = false;
    if (_at(token_type::semi_colon)) {
      _take();
    } else if (_at(token_type::left_brace)) {
      braced = true;
      const token open = _take();
      auto block = _parse_member_block(open);
      if (!block)
        return std::unexpected(std::move(block.error()));

      for (auto &member : block->constraints) {
        if (auto res = _insert_entry(definition, std::string(member.key),
                                     std::move(member.val), member.key_span);
            !res)
          return res;
      }

      if (!block->nested.empty()) {
        value nested_value(std::move(block->nested));
        nested_value.set_span(block->span);
        if (auto res = _insert_entry(definition, "fields",
                                     std::move(nested_value), open.span);
            !res)
          return res;
      }
    } else {
      return _fail_here(diag_code::unexpected_token,
                        "';' or '{' after field type");
    }

    value definition_value(std::move(definition));
    definition_value.set_span(
        braced ? _join(name_token.span, _prev().span)
               : _join(name_token.span, type_token.span));

    std::string name{name_token.content};
    if (top_level)
      return _insert_declaration(nested, std::move(name),
                                 std::move(definition_value), name_token.span);

    return _insert_entry(nested, std::move(name), std::move(definition_value),
                         name_token.span);
  }
};

} // namespace

std::expected<parsed_schema, diagnostic>
parse_schema_value(std::span<const token> tokens) {
  if (tokens.empty())
    return std::unexpected(make_error(diag_code::unexpected_token, no_span,
                                      "empty token stream"));

  return schema_parser(tokens).parse_file();
}

} // namespace orchard::dot::detail
