#pragma once

#include <expected>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/model/value.hpp>
#include <orchard/dot/syntax/directive.hpp>
#include <orchard/dot/syntax/lexer.hpp>
#include <span>

/// \file parser.hpp
/// \brief Grammar: token stream → `value` document.
///
/// `parse()` handles plain documents (directives rejected); `parse_document()`
/// additionally accepts one top-of-file directive and returns it alongside
/// the root. Both enforce the format rules: `key = value;`, `key { ... }`
/// shorthand, identifier keys, duplicate-key rejection, 64-bit integers,
/// nesting limited to `max_nesting_depth`, and semicolons required.
namespace orchard::dot {

/// \brief Maximum table/list nesting depth accepted by the parser and writer.
///
/// Deeper inputs fail with `diag_code::nesting_too_deep` instead of
/// recursing unboundedly.
inline constexpr int max_nesting_depth = 128;

/// \brief A parsed document: the data-model root plus its preamble directive.
///
/// The directive is metadata only — `root` never contains it. For
/// `parse()`, or documents without a directive, `directive.kind` is
/// `schema_directive_kind::none`.
struct document {
  /// \brief Parsed data model; always a table at the top level.
  value root;
  /// \brief Schema-resolution directive seen before the content, if any.
  schema_directive directive;
};

/// \brief Parses tokens for a plain document (no directive allowed).
///
/// \param tokens Token stream including the terminating `eof`.
/// \returns The table root value, or the first syntax error
///   (`unexpected_token`, `expected_semicolon`, `expected_value`,
///   `duplicate_key`, `integer_overflow`, `float_out_of_range`,
///   `nesting_too_deep`). A leading directive is an error here.
[[nodiscard]] std::expected<value, diagnostic>
parse(std::span<const token> tokens);

/// \brief Parses tokens, accepting one top-of-file directive.
///
/// At most one directive line may precede the content: the primitive
/// `@schema` / `@no-schema` / `@contained` forms, or a host-defined tag
/// such as `@cherry`. Duplicates and directives elsewhere are errors.
/// Directives are returned in `document::directive`, never in
/// `document::root`; custom tags appear in `directive.tag` without the
/// leading `@`.
///
/// \param tokens Token stream including the terminating `eof`.
/// \returns The document (root + directive), or the first syntax error.
[[nodiscard]] std::expected<document, diagnostic>
parse_document(std::span<const token> tokens);

} // namespace orchard::dot
