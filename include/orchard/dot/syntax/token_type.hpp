#pragma once

#include <cstdint>
#include <string_view>

/// \file token_type.hpp
/// \brief Lexer token kinds and their printable names.
namespace orchard::dot {

/// \brief Kind of one lexer `token`.
///
/// Literals carry their source text in `token::content`; punctuation and
/// directives are identified by kind alone. The `directive_*` kinds only
/// appear as the very first token (`@schema`, `@no-schema`, `@contained`,
/// or a host-defined tag such as `@cherry`); `unknown` is never emitted
/// by the lexer proper (it exists for completeness), and `eof` terminates
/// every token stream.
enum class token_type : std::uint8_t {
  /// \brief Bare identifier (`[A-Za-z_][A-Za-z0-9_]*`); keys and keywords.
  identifier,

  /// \brief Signed 64-bit integer literal (`42`, `-7`, `+3`).
  integer_literal,
  /// \brief Floating-point literal (`0.75`, `-2.5e3`); always contains `.`/`e`.
  float_literal,
  /// \brief Quoted string literal, including quotes and escapes.
  string_literal,
  /// \brief The `true` keyword.
  true_literal,
  /// \brief The `false` keyword.
  false_literal,

  /// \brief `=` separating a key from its value.
  equals,
  /// \brief `:` separating a field name from its type in schemas.
  colon,
  /// \brief `?` marking an optional schema field (`type?`).
  question,
  /// \brief `;` terminating a `key = value` entry.
  semi_colon,
  /// \brief `,` separating list items (trailing comma allowed).
  comma,
  /// \brief `{` opening a table or section.
  left_brace,
  /// \brief `}` closing a table or section.
  right_brace,
  /// \brief `[` opening a list.
  left_bracket,
  /// \brief `]` closing a list.
  right_bracket,

  /// \brief Top-of-file `@schema "path"` directive.
  directive_schema,
  /// \brief Top-of-file `@no-schema` directive.
  directive_no_schema,
  /// \brief Top-of-file `@contained` directive.
  directive_contained,
  /// \brief Top-of-file host-defined directive tag (`@cherry`).
  directive_custom,

  /// \brief Placeholder; never produced by the lexer.
  unknown,
  /// \brief End of input; always the final token.
  eof,
};

/// \brief Returns the stable snake_case name of a token kind.
///
/// Used in `unexpected_token` messages (e.g. `"semi_colon"`).
///
/// \param type Token kind to name.
inline constexpr std::string_view to_str(token_type type) noexcept {
  switch (type) {
  case token_type::identifier:
    return "identifier";

  case token_type::integer_literal:
    return "integer_literal";
  case token_type::float_literal:
    return "float_literal";
  case token_type::string_literal:
    return "string_literal";
  case token_type::true_literal:
    return "true_literal";
  case token_type::false_literal:
    return "false_literal";

  case token_type::equals:
    return "equals";
  case token_type::colon:
    return "colon";
  case token_type::question:
    return "question";
  case token_type::semi_colon:
    return "semi_colon";
  case token_type::comma:
    return "comma";
  case token_type::left_brace:
    return "left_brace";
  case token_type::right_brace:
    return "right_brace";
  case token_type::left_bracket:
    return "left_bracket";
  case token_type::right_bracket:
    return "right_bracket";

  case token_type::directive_schema:
    return "directive_schema";
  case token_type::directive_no_schema:
    return "directive_no_schema";
  case token_type::directive_contained:
    return "directive_contained";
  case token_type::directive_custom:
    return "directive_custom";

  case token_type::eof:
    return "eof";
  case token_type::unknown:
    return "unknown";
  }

  return {};
}

} // namespace orchard::dot
