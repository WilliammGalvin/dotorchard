#include "syntax/parser_base.hpp"

#include <expected>
#include <orchard/dot/base/diagnostic.hpp>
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

  std::expected<value, diagnostic> parse_file() {
    table root;
    if (auto res = _parse_block_entries(root, nullptr); !res)
      return std::unexpected(std::move(res.error()));

    const auto span = _join(_tokens.front().span, _tokens.back().span);
    return value(std::move(root)).with_span(span);
  }

protected:
  status _parse_block_entries(table &out, const token *open) override {
    return _parse_document_entries(out, open);
  }

private:
};

} // namespace

std::expected<value, diagnostic> parse(std::span<const token> tokens) {
  if (tokens.empty())
    return std::unexpected(make_error(diag_code::unexpected_token, no_span,
                                      "empty token stream"));

  return document_parser(tokens).parse_file();
}

} // namespace orchard::dot
