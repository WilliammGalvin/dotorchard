#include "syntax/parser_base.hpp"

#include <expected>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/syntax/directive.hpp>
#include <orchard/dot/syntax/parser.hpp>
#include <orchard/dot/syntax/token_type.hpp>
#include <span>
#include <string>

namespace orchard::dot {

namespace {

class document_parser : public detail::parser_base {
public:
  explicit document_parser(std::span<const token> tokens)
      : parser_base(tokens) {}

  std::expected<document, diagnostic> parse_file() {
    schema_directive directive;
    if (auto res = _parse_directive(directive); !res)
      return std::unexpected(std::move(res.error()));

    table root;
    if (auto res = _parse_block_entries(root, nullptr); !res)
      return std::unexpected(std::move(res.error()));

    const auto span = _join(_tokens.front().span, _tokens.back().span);

    document doc;
    doc.root = value(std::move(root)).with_span(span);
    doc.directive = std::move(directive);
    return doc;
  }

protected:
  status _parse_block_entries(table &out, const token *open) override {
    return _parse_document_entries(out, open);
  }

private:
  // Parses the optional top-of-file directive. The lexer strips
  // whitespace and comments, so a directive prefix in the token stream is
  // exactly "directive tokens before any content tokens".
  status _parse_directive(schema_directive &out) {
    if (!_is_directive(_curr().type))
      return {};

    const token directive_token = _take();

    if (directive_token.type == token_type::directive_schema) {
      if (!_at(token_type::string_literal))
        return _fail_here(diag_code::unexpected_token,
                          "a string literal after '@schema'");

      const token path_token = _take();
      const auto body =
          path_token.content.substr(1, path_token.content.size() - 2);
      out.kind = schema_directive_kind::schema_path;
      out.path = _decode_string_body(body);
      out.span = _join(directive_token.span, path_token.span);
    } else if (directive_token.type == token_type::directive_no_schema) {
      out.kind = schema_directive_kind::no_schema;
      out.span = directive_token.span;
    } else {
      out.kind = schema_directive_kind::custom;
      out.tag = std::string(directive_token.content.substr(1));
      out.span = directive_token.span;
      if (out.tag == "import" || out.tag == "type" || out.tag == "enum")
        return std::unexpected(make_error(
            diag_code::unresolved_directive, out.span,
            "@" + out.tag +
                " is only allowed in schema files; documents take @schema, "
                "@no-schema, or a host-defined @tag"));
    }

    if (_is_directive(_curr().type))
      return std::unexpected(
          make_error(diag_code::unexpected_token, _curr().span,
                     "at most one directive is allowed per file")
              .with_note(directive_token.span,
                         "first directive appears here"));

    return {};
  }
};

} // namespace

std::expected<document, diagnostic>
parse_document(std::span<const token> tokens) {
  if (tokens.empty())
    return std::unexpected(make_error(diag_code::unexpected_token, no_span,
                                      "empty token stream"));

  return document_parser(tokens).parse_file();
}

std::expected<value, diagnostic> parse(std::span<const token> tokens) {
  auto doc = parse_document(tokens);
  if (!doc)
    return std::unexpected(std::move(doc.error()));

  return std::move(doc->root);
}

} // namespace orchard::dot
