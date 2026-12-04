#pragma once

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/base/span.hpp>
#include <orchard/dot/syntax/token_type.hpp>
#include <string_view>
#include <vector>

/// \file lexer.hpp
/// \brief Tokenizer: raw text → `token` stream.
///
/// `lexer(source, file).lex()` scans the whole input and returns the token
/// list (always terminated by `eof`) or the first lexical `diagnostic`
/// (`unexpected_character`, `unterminated_string`, `newline_in_string`,
/// `invalid_escape`, `malformed_number`). Comments (`#` to end of line)
/// and whitespace are skipped; `token::content` borrows from the input
/// text, so the source must outlive the tokens.
namespace orchard::dot {

/// \brief One lexical unit: kind, source text, and location.
///
/// `content` is a view into the lexed source (for a string literal it
/// includes the quotes and escapes; unescaping happens in the parser).
/// `span` covers the same text and carries the `file_id` the lexer was
/// constructed with.
struct token {
  /// \brief What kind of text this token holds.
  token_type type;
  /// \brief Raw source text of the token (borrowed from the input).
  std::string_view content;
  /// \brief Location of the token in its source file.
  source_span span;
};

/// \brief Single-shot tokenizer over one source text.
///
/// A lexer is constructed for one input and used once: `lex()` scans to
/// end of input and returns the tokens. It is a lightweight view holder
/// (source text + file id + cursor), not thread-safe during `lex()`.
class lexer {
public:
  /// \brief Owned list of tokens produced by `lex()`.
  using token_list = std::vector<token>;

  /// \brief Prepares to scan `source` attributed to file `file`.
  ///
  /// \param source Text to scan; must outlive the returned tokens.
  /// \param file File id recorded in every token's span (default 0).
  explicit lexer(std::string_view source, file_id file = 0) noexcept
      : _source(source), _file(file) {}

  /// \brief Scans the entire input.
  ///
  /// \returns All tokens including the final `eof`, or the first lexical
  ///   error encountered.
  [[nodiscard]] std::expected<token_list, diagnostic> lex();

private:
  using lex_result = std::expected<token, diagnostic>;

  std::string_view _source;
  file_id _file;
  std::size_t _pos{0};
  token_list _tokens{};

  [[nodiscard]] bool _at_end() const noexcept { return _pos >= _source.size(); }

  [[nodiscard]] char _peek(std::size_t ahead = 0) const noexcept;

  void _advance(std::size_t count = 1) noexcept {
    _pos = std::min(_pos + count, _source.size());
  }

  void _skip_whitespace_and_comments() noexcept;

  template <typename Pred>
    requires std::predicate<Pred, char>
  void _advance_while(Pred pred) noexcept(noexcept(pred(char{}))) {
    while (!_at_end() && pred(_peek()))
      _advance();
  }

  [[nodiscard]] source_span _span(std::size_t begin,
                                  std::size_t end) const noexcept {
    return {_file, static_cast<std::uint32_t>(begin),
            static_cast<std::uint32_t>(end)};
  }

  [[nodiscard]] token _make(token_type type, std::size_t begin) const noexcept {
    return {type, _source.substr(begin, _pos - begin), _span(begin, _pos)};
  }

  [[nodiscard]] std::unexpected<diagnostic>
  _fail(diag_code code, std::size_t begin, std::size_t end) const {
    return std::unexpected(make_error(code, _span(begin, end)));
  }

  lex_result _lex_next();
  lex_result _lex_directive();
  lex_result _lex_string();
  lex_result _lex_number();
  lex_result _lex_symbol();
  lex_result _lex_ident();
};

} // namespace orchard::dot
