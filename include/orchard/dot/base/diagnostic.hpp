#pragma once

#include <cstdint>
#include <orchard/dot/base/file_io.hpp>
#include <orchard/dot/base/source_file.hpp>
#include <orchard/dot/base/span.hpp>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// \file diagnostic.hpp
/// \brief Error model: severities, codes, diagnostics, and rendering.
///
/// Every failure in the library is reported as a `diagnostic` (single
/// lexer/parser/conversion error) or a `diagnostics` vector (schema and
/// validation failures, which aggregate). Diagnostics carry a `source_span`
/// back into the `source_map` so `render()` / `render_all()` can print
/// `file:line:column`, the message, the `[code]`, and a source snippet.
///
/// Parse failures use `std::expected<T, diagnostic>`; schema and validation
/// failures use `std::expected<T, diagnostics>` or a bare `diagnostics`
/// vector. Build diagnostics with `make_error()` / `make_io_error()`.
namespace orchard::dot {

class source_map;

/// \brief Severity of a single diagnostic.
///
/// Most diagnostics produced by the library are `error`. `warning` and
/// `note` exist so callers and future passes can attach non-fatal context;
/// `has_errors()` distinguishes them.
enum class severity : std::uint8_t {
  /// \brief A fatal problem; the operation failed.
  error,
  /// \brief A non-fatal concern; the operation may still succeed.
  warning,
  /// \brief Additional context attached to another diagnostic.
  note
};

/// \brief Machine-readable category of a diagnostic.
///
/// Codes are grouped by the pass that emits them: I/O, lexer, parser,
/// validator/schema, writer, and the auto-load schema-resolution step.
/// Use `code_name()` for the stable string form and `default_message()`
/// for the generic message.
enum class diag_code : std::uint16_t {
  /// \brief File-system failure (wrapped `io_error`; see `make_io_error()`).
  io_failure,

  // lexer
  /// \brief An unexpected character in the input.
  unexpected_character,
  /// \brief A string literal was never closed.
  unterminated_string,
  /// \brief A raw newline appeared inside a string literal.
  newline_in_string,
  /// \brief An unknown `\`-escape in a string literal.
  invalid_escape,
  /// \brief A number literal is malformed.
  malformed_number,

  // parser
  /// \brief A token appeared where the grammar forbids it.
  unexpected_token,
  /// \brief A `key = value` entry is missing its `;`.
  expected_semicolon,
  /// \brief A value was expected but something else was found.
  expected_value,
  /// \brief The same key appeared twice in one table.
  duplicate_key,
  /// \brief An integer literal does not fit in 64-bit signed range.
  integer_overflow,
  /// \brief A float literal is out of `double` range.
  float_out_of_range,
  /// \brief Nesting exceeded `max_nesting_depth` (128).
  nesting_too_deep,

  // validator
  /// \brief A value's type does not match the schema (`from_value` too).
  type_mismatch,
  /// \brief A required key is absent.
  missing_key,
  /// \brief A key is not declared by the schema (and `allow_unknown` is off).
  unknown_key,
  /// \brief A numeric/string/list value violates a min/max/size constraint.
  out_of_range,
  /// \brief A value is not among the schema's `one_of` alternatives.
  not_one_of,
  /// \brief A list with `unique = true` contains a duplicate item.
  duplicate_item,
  /// \brief A schema file itself is malformed or inconsistent.
  invalid_schema,

  // writer
  /// \brief A key is not a valid identifier and cannot be written.
  invalid_key,
  /// \brief A NaN or infinite float cannot be represented in the format.
  non_finite_float,
  /// \brief The document root is not a table; only tables can be written.
  root_not_table,

  // auto-load (schema-directive resolution)
  /// \brief No schema could be resolved for a document (fail-closed).
  missing_schema,
  /// \brief `@schema` points at the sibling schema the loader would find
  /// without a directive. Always a `warning`; the load still succeeds.
  redundant_directive,
  /// \brief A custom directive tag had no host resolver, or the resolver
  /// declined it.
  unresolved_directive,
  /// \brief A schema file carries a document directive (`@schema`,
  /// `@no-schema`, or a custom tag). Schema files never
  /// take directives; directives are document-only.
  directive_in_schema,
  /// \brief Schema `@import` statements form a cycle.
  import_cycle,
  /// \brief A string value is not a valid RFC 3339 timestamp.
  invalid_timestamp,
};

/// \brief Follow-up context attached to a `diagnostic`.
///
/// Rendered after the main diagnostic as `note:` lines, each with its own
/// span and snippet (for example "first defined here" for duplicates).
struct diagnostic_note {
  /// \brief Location the note refers to.
  source_span span;
  /// \brief Human-readable explanation.
  std::string message;
};

/// \brief A single error (or warning) with location, code, and context.
///
/// Construct with `make_error()` or `make_io_error()`. Chain `.with_note()`
/// to attach context. A list of these (`diagnostics`) is what the
/// schema/validation pipeline returns.
struct diagnostic {
  /// \brief How serious this diagnostic is (usually `severity::error`).
  severity level{severity::error};
  /// \brief Machine-readable category (see `diag_code`).
  diag_code code{};
  /// \brief Location in the source map, or `no_span` when synthetic.
  source_span span{};
  /// \brief Human-readable message.
  std::string message;
  /// \brief Extra context notes rendered after the main message.
  std::vector<diagnostic_note> notes;

  /// \brief Appends a note and returns the diagnostic for chaining.
  ///
  /// \param note_span Location the note points at.
  /// \param note_message Explanation for the note.
  /// \returns The same diagnostic, moved, with the note attached.
  [[nodiscard]] diagnostic with_note(source_span note_span,
                                     std::string note_message) && {
    notes.push_back({note_span, std::move(note_message)});
    return std::move(*this);
  }
};

/// \brief An aggregated list of diagnostics.
///
/// Schema loading, validation, and the `load` / `load_model` /
/// `load_model_all` pipeline return all errors they found so callers can show
/// every problem at once with `render_all()`.
using diagnostics = std::vector<diagnostic>;

/// \brief Returns the stable snake_case name of a code (e.g. `"duplicate_key"`).
///
/// Used by `render()` in the trailing `[code]` suffix.
[[nodiscard]] std::string_view code_name(diag_code code) noexcept;

/// \brief Returns the generic message for a code.
///
/// `make_error(code, span)` uses this as the message. Specific call sites
/// usually pass an explicit, more detailed message instead.
[[nodiscard]] std::string_view default_message(diag_code code) noexcept;

/// \brief Builds a diagnostic with the code's default message.
///
/// \param code Category of the error.
/// \param span Location to point at, or `no_span` when synthetic.
[[nodiscard]] diagnostic make_error(diag_code code, source_span span);

/// \brief Builds a diagnostic with an explicit message.
///
/// \param code Category of the error.
/// \param span Location to point at, or `no_span` when synthetic.
/// \param message Detailed, human-readable description.
[[nodiscard]] diagnostic make_error(diag_code code, source_span span,
                                    std::string message);

/// \brief Builds a non-fatal `warning` diagnostic with an explicit message.
///
/// Warnings never fail the operation: `has_errors()` ignores them, and the
/// `load()` pipeline reports them in `loaded_document::warnings` alongside
/// the successful result.
///
/// \param code Category of the warning (e.g. `redundant_directive`).
/// \param span Location to point at, or `no_span` when synthetic.
/// \param message Detailed, human-readable description.
[[nodiscard]] diagnostic make_warning(diag_code code, source_span span,
                                      std::string message);

/// \brief Builds an `io_failure` diagnostic from a path and an `io_error`.
///
/// The message has the form `"<path>: <io description>"` and the span is
/// `no_span` because no source location exists.
///
/// \param path The file that could not be read.
/// \param error Why reading failed.
[[nodiscard]] diagnostic make_io_error(const file_path &path, io_error error);

/// \brief Returns true when at least one entry in `list` is an error.
///
/// Warnings and notes alone do not count: validation callers use this to
/// decide whether to fail (`load` fails only when this is true).
///
/// \param list Diagnostics to inspect.
[[nodiscard]] bool has_errors(std::span<const diagnostic> list) noexcept;

/// \brief Renders one diagnostic with `file:line:column`, snippet, and notes.
///
/// The span is resolved through `map`; spans without a file omit the
/// location prefix and snippet. The output ends with a newline.
///
/// \param d Diagnostic to render.
/// \param map Source map the diagnostic's spans refer to. Must outlive `d`.
[[nodiscard]] std::string render(const diagnostic &d, const source_map &map);

/// \brief Renders a list of diagnostics, separated by blank lines.
///
/// Equivalent to joining `render()` over each entry. Returns an empty
/// string for an empty list.
///
/// \param list Diagnostics to render.
/// \param map Source map the spans refer to.
[[nodiscard]] std::string render_all(std::span<const diagnostic> list,
                                     const source_map &map);

} // namespace orchard::dot
