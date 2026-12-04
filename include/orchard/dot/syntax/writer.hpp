#pragma once

#include <cstddef>
#include <expected>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/model/value.hpp>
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

} // namespace orchard::dot
