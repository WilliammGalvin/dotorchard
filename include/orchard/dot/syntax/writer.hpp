#pragma once

#include <cstddef>
#include <expected>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/model/value.hpp>
#include <orchard/dot/syntax/parser.hpp>
#include <string>

/// \file writer.hpp
/// \brief Serializer: `value` document → canonical `.orchard` text.
///
/// `write()` renders a table-rooted document back to source text, emitting
/// `key = value;` entries and the `key { ... }` shorthand for nested
/// tables. Scalar-only lists that fit are kept inline; everything else is
/// expanded one item per line.
namespace orchard::dot {

/// \brief Formatting knobs for `write()`.
///
/// Only layout is affected; the output always parses back to an equal
/// value.
struct write_options {
  /// \brief Spaces per nesting level.
  int indent{2};
  /// \brief Max width (including indentation) for keeping a scalar list inline.
  std::size_t max_inline_width{80};
};

/// \brief Serializes a document to `.orchard` source text.
///
/// Requirements: `root` must be a table (`root_not_table` otherwise), keys
/// must be valid identifiers (`invalid_key`), floats must be finite
/// (`non_finite_float`), and nesting must stay within
/// `max_nesting_depth` (`nesting_too_deep`).
///
/// \param root Table value to serialize (usually from `parse_*` /
///   `load_path` or built with `table` / `table_builder`).
/// \param opts Layout options (indentation, inline width).
/// \returns The formatted document text, or the first write error.
///   The returned text ends with a newline after every entry.
///
/// Example:
/// \code
/// value cfg = table{}.set("name", "cherry").set("opt_level", 2);
/// auto text = write(cfg); // "name = \"cherry\";\nopt_level = 2;\n"
/// \endcode
[[nodiscard]] std::expected<std::string, diagnostic>
write(const value &root, const write_options &opts = {});

/// \brief Serializes a document with its directive preamble.
///
/// Same as `write()`, but emits the document's directive first
/// (`@schema "path"`, `@no-schema`, `@contained`, or a host-defined
/// `@tag`), so the result reloads through `load()` without a sibling
/// schema — except `@contained`, whose embedded `schema` block is consumed
/// by loading and therefore not retained (reloading such output needs the
/// schema by another route). A document with
/// `schema_directive_kind::none` writes exactly like `write()`.
///
/// \param directive Directive preamble (for example from
///   `parse_document()` or `loaded_document::directive`).
/// \param root Table value to serialize (same requirements as `write()`).
/// \param opts Layout options (indentation, inline width).
/// \returns The formatted document text, or the first write error.
[[nodiscard]] std::expected<std::string, diagnostic>
write_document(const schema_directive &directive, const value &root,
               const write_options &opts = {});

/// \brief Serializes a parsed document with its directive preamble.
///
/// Equivalent to `write_document(doc.directive, doc.root, opts)`.
[[nodiscard]] inline std::expected<std::string, diagnostic>
write_document(const document &doc, const write_options &opts = {}) {
  return write_document(doc.directive, doc.root, opts);
}

} // namespace orchard::dot
