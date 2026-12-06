#pragma once

// Internal shared recursive-descent core for the document parser and the
// schema-declaration parser. This header lives under src/ and is never
// installed; do not include it from public headers.

#include <cerrno>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <expected>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/model/value.hpp>
#include <orchard/dot/syntax/lexer.hpp>
#include <orchard/dot/syntax/parser.hpp>
#include <span>
#include <string>
#include <string_view>

namespace orchard::dot::detail {

enum class double_parse_result { ok, out_of_range, malformed };

inline double_parse_result parse_double(std::string_view text, double &out) {
#if defined(_LIBCPP_VERSION)
  // libc++ does not currently provide floating-point std::from_chars.
  std::string buffer(text);
  char *end = nullptr;
  errno = 0;
  out = std::strtod(buffer.c_str(), &end);

  if (end != buffer.c_str() + buffer.size())
    return double_parse_result::malformed;

  if (errno == ERANGE)
    return double_parse_result::out_of_range;

  return double_parse_result::ok;
#else
  const auto [ptr, ec] =
      std::from_chars(text.data(), text.data() + text.size(), out);

  if (ec == std::errc::result_out_of_range)
    return double_parse_result::out_of_range;

  if (ec != std::errc{} || ptr != text.data() + text.size())
    return double_parse_result::malformed;

  return double_parse_result::ok;
#endif
}

class parser_base {
public:
  using vresult = std::expected<value, diagnostic>;
  using status = std::expected<void, diagnostic>;

  virtual ~parser_base() = default;

protected:
  explicit parser_base(std::span<const token> tokens) : _tokens(tokens) {}

  class depth_guard {
  public:
    explicit depth_guard(parser_base &p) : _parser(p) { ++_parser._depth; }
    ~depth_guard() { --_parser._depth; }

  private:
    parser_base &_parser;
  };

  const token &_curr() const { return _tokens[_pos]; }

  const token &_prev() const { return _tokens[_pos - 1]; }

  bool _at(token_type type) const { return _curr().type == type; }

  const token &_take() {
    const auto &tok = _curr();
    if (tok.type != token_type::eof)
      ++_pos;

    return tok;
  }

  static source_span _join(source_span a, source_span b) {
    return {a.file, a.begin, b.end};
  }

  static std::string _describe(const token &tok) {
    if (tok.type == token_type::eof)
      return "end of file";

    return "'" + std::string(tok.content) + "'";
  }

  static constexpr bool _is_directive(token_type type) noexcept {
    return type == token_type::directive_schema ||
           type == token_type::directive_no_schema ||
           type == token_type::directive_contained ||
           type == token_type::directive_custom;
  }

  std::unexpected<diagnostic> _fail_misplaced_directive() const {
    return std::unexpected(make_error(
        diag_code::unexpected_token, _curr().span,
        "directive '" + std::string(_curr().content) +
            "' must appear at the top of the file before any content"));
  }

  // Decodes the body of a string literal (without the surrounding quotes),
  // applying the same escape sequences as _parse_string.
  static std::string _decode_string_body(std::string_view body) {
    std::string out;
    out.reserve(body.size());
    for (std::size_t i = 0; i < body.size(); ++i) {
      if (body[i] != '\\') {
        out += body[i];
        continue;
      }

      switch (body[++i]) {
      case 'n':
        out += '\n';
        break;
      case 't':
        out += '\t';
        break;
      case 'r':
        out += '\r';
        break;
      case '0':
        out += '\0';
        break;

      default:
        out += body[i];
        break;
      }
    }

    return out;
  }

  std::unexpected<diagnostic> _fail_here(diag_code code,
                                        const std::string &expected) const {
    return std::unexpected(
        make_error(code, _curr().span,
                   "expected " + expected + ", found " + _describe(_curr())));
  }

  std::unexpected<diagnostic> _fail_after_prev(diag_code code,
                                              const std::string &msg) const {
    const auto end = _prev().span.end;
    return std::unexpected(
        make_error(code, {_prev().span.file, end, end}, msg));
  }

  std::expected<void, diagnostic> _check_depth() const {
    if (_depth > max_nesting_depth)
      return std::unexpected(make_error(
          diag_code::nesting_too_deep, _curr().span,
          "nesting deeper than " + std::to_string(max_nesting_depth)));

    return {};
  }

  status _insert_entry(table &out, std::string key, value val,
                       source_span key_span) {
    std::string label{key};
    auto [where, inserted] =
        out.insert(entry{std::move(key), std::move(val), key_span});
    if (!inserted)
      return std::unexpected(
          make_error(diag_code::duplicate_key, key_span,
                     "duplicate key '" + label + "'")
              .with_note(where->key_span, "first defined here"));

    return {};
  }

  virtual status _parse_block_entries(table &out, const token *open) = 0;

  status _parse_document_entries(table &out, const token *open) {
    while (true) {
      if (open) {
        if (_at(token_type::right_brace))
          return {};

        if (_at(token_type::eof))
          return std::unexpected(
              make_error(diag_code::unexpected_token, _curr().span,
                         "expected '}', found end of file")
                  .with_note(open->span, "unclosed '{' opened here"));
      } else if (_at(token_type::eof)) {
        return {};
      }

      if (auto res = _parse_document_item(out); !res)
        return res;
    }
  }

  status _parse_document_item(table &out) {
    if (_is_directive(_curr().type))
      return _fail_misplaced_directive();

    if (!_at(token_type::identifier))
      return _fail_here(diag_code::unexpected_token, "a key");

    const token key_token = _take();
    std::string key{key_token.content};

    vresult val = [&]() -> vresult {
      if (_at(token_type::equals)) {
        _take();

        auto v = _parse_value();
        if (!v)
          return v;

        if (!_at(token_type::semi_colon))
          return _fail_after_prev(diag_code::expected_semicolon,
                                  "expected ';' after value");

        _take();
        return v;
      }

      if (_at(token_type::left_brace))
        return _parse_table();

      return _fail_here(diag_code::unexpected_token, "'=' or '{' after key");
    }();

    if (!val)
      return std::unexpected(std::move(val.error()));

    return _insert_entry(out, std::move(key), std::move(*val),
                         key_token.span);
  }

  vresult _parse_value() {
    if (_is_directive(_curr().type))
      return _fail_misplaced_directive();

    switch (_curr().type) {
    case token_type::string_literal:
      return _parse_string();

    case token_type::integer_literal:
      return _parse_integer();

    case token_type::float_literal:
      return _parse_float();

    case token_type::left_bracket:
      return _parse_list();

    case token_type::left_brace:
      return _parse_table();

    case token_type::identifier: {
      const auto &token = _curr();
      if (token.content == "true" || token.content == "false") {
        _take();
        return value(token.content == "true").with_span(token.span);
      }

      return _fail_here(diag_code::expected_value, "a value");
    }

    default:
      return _fail_here(diag_code::expected_value, "a value");
    }
  }

  vresult _parse_table() {
    const token open = _take();
    depth_guard guard(*this);
    if (auto depth = _check_depth(); !depth)
      return std::unexpected(std::move(depth.error()));

    table t;
    if (auto res = _parse_block_entries(t, &open); !res)
      return std::unexpected(std::move(res.error()));

    const token close = _take();
    return value(std::move(t)).with_span(_join(open.span, close.span));
  }

  vresult _parse_list() {
    const token open = _take();
    depth_guard guard(*this);
    if (auto depth = _check_depth(); !depth)
      return std::unexpected(std::move(depth.error()));

    value_list items;
    while (!_at(token_type::right_bracket)) {
      if (_at(token_type::eof))
        return std::unexpected(
            make_error(diag_code::unexpected_token, _curr().span,
                       "expected ']', found end of file")
                .with_note(open.span, "unclosed '[' opened here"));

      auto v = _parse_value();
      if (!v)
        return v;
      items.push_back(std::move(*v));

      if (_at(token_type::comma)) {
        _take();
        continue;
      }

      if (!_at(token_type::right_bracket))
        return _fail_here(diag_code::unexpected_token, "',' or ']'");
    }

    const token close = _take();
    return value(std::move(items)).with_span(_join(open.span, close.span));
  }

  vresult _parse_string() {
    const token tok = _take();
    const auto body = tok.content.substr(1, tok.content.size() - 2);
    return value(_decode_string_body(body)).with_span(tok.span);
  }

  vresult _parse_integer() {
    const token tok = _take();
    auto text = tok.content;
    if (!text.empty() && text.front() == '+')
      text.remove_prefix(1);

    std::int64_t v{};
    const auto [ptr, ec] =
        std::from_chars(text.data(), text.data() + text.size(), v);
    if (ec == std::errc::result_out_of_range)
      return std::unexpected(make_error(diag_code::integer_overflow, tok.span));

    if (ec != std::errc{} || ptr != text.data() + text.size())
      return std::unexpected(make_error(diag_code::malformed_number, tok.span));

    return value(v).with_span(tok.span);
  }

  vresult _parse_float() {
    const token tok = _take();
    auto text = tok.content;
    if (!text.empty() && text.front() == '+')
      text.remove_prefix(1);

    double v{};
    const auto result = parse_double(text, v);
    if (result == double_parse_result::out_of_range)
      return std::unexpected(
          make_error(diag_code::float_out_of_range, tok.span));

    if (result == double_parse_result::malformed)
      return std::unexpected(make_error(diag_code::malformed_number, tok.span));

    return value(v).with_span(tok.span);
  }

  std::span<const token> _tokens;
  std::size_t _pos{0};
  int _depth{0};
};

} // namespace orchard::dot::detail
