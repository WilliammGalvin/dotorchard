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

  std::expected<value, diagnostic> parse_file() {
    table root;
    if (auto res = _parse_root(root); !res)
      return std::unexpected(std::move(res.error()));

    const auto span = _join(_tokens.front().span, _tokens.back().span);
    return value(std::move(root)).with_span(span);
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

  status _parse_root(table &root) {
    while (!_at(token_type::eof)) {
      if (!_at(token_type::identifier))
        return _fail_here(diag_code::unexpected_token, "'fields' or a key");

      const token key_token = _take();

      if (key_token.content == "fields" && _at(token_type::left_brace)) {
        const token open = _take();
        auto block = _parse_member_block(open);
        if (!block)
          return std::unexpected(std::move(block.error()));

        // Stray `key = value` members land in the fields table, where the
        // schema builder reports them as malformed definitions.
        table fields_table = std::move(block->nested);
        for (auto &member : block->constraints) {
          if (auto res = _insert_entry(fields_table, std::string(member.key),
                                       std::move(member.val), member.key_span);
              !res)
            return res;
        }

        value fields_value(std::move(fields_table));
        fields_value.set_span(block->span);
        if (auto res = _insert_entry(root, "fields", std::move(fields_value),
                                     key_token.span);
            !res)
          return res;
        continue;
      }

      if (_at(token_type::equals)) {
        _take();

        auto v = _parse_value();
        if (!v)
          return std::unexpected(std::move(v.error()));

        if (!_at(token_type::semi_colon))
          return _fail_after_prev(diag_code::expected_semicolon,
                                  "expected ';' after value");

        _take();

        std::string key{key_token.content};
        if (auto res = _insert_entry(root, std::move(key), std::move(*v),
                                     key_token.span);
            !res)
          return res;
        continue;
      }

      if (_at(token_type::colon))
        return std::unexpected(make_error(
            diag_code::invalid_schema, key_token.span,
            "field '" + std::string(key_token.content) +
                "' must be declared inside a 'fields' table"));

      return _fail_here(diag_code::unexpected_token, "'=' or '{' after key");
    }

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
    if (!_at(token_type::identifier))
      return _fail_here(diag_code::unexpected_token, "a field or key");

    const token key_token = _take();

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

  status _parse_decl(table &nested, const token &name_token) {
    _take(); // ':'

    if (!_at(token_type::identifier))
      return _fail_here(diag_code::unexpected_token, "a type after ':'");

    const token type_token = _take();
    if (!parse_schema_type(type_token.content))
      return std::unexpected(make_error(
          diag_code::invalid_schema, type_token.span,
          "field '" + std::string(name_token.content) + "' has unknown type '" +
              std::string(type_token.content) + "'"));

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
    return _insert_entry(nested, std::move(name), std::move(definition_value),
                         name_token.span);
  }
};

} // namespace

std::expected<value, diagnostic>
parse_schema_value(std::span<const token> tokens) {
  if (tokens.empty())
    return std::unexpected(make_error(diag_code::unexpected_token, no_span,
                                      "empty token stream"));

  // Directives are document-only: a schema file carrying one fails here
  // with a dedicated diagnostic instead of a generic parse error.
  if (tokens[0].type == token_type::directive_schema ||
      tokens[0].type == token_type::directive_no_schema ||
      tokens[0].type == token_type::directive_contained ||
      tokens[0].type == token_type::directive_custom)
    return std::unexpected(make_error(
        diag_code::directive_in_schema, tokens[0].span,
        "schema files never take directives; directives such as '" +
            std::string(tokens[0].content) + "' are document-only"));

  return schema_parser(tokens).parse_file();
}

} // namespace orchard::dot::detail
