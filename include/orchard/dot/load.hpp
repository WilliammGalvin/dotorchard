#pragma once

#include <expected>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/base/file_io.hpp>
#include <orchard/dot/base/source_file.hpp>
#include <orchard/dot/model/value.hpp>
#include <string>

/// \file load.hpp
/// \brief Low-level unvalidated loading: text/file → `value`.
///
/// These loaders parse only — no schema is consulted and no defaults are
/// applied. For normal documents use `load()` / `load_model<T>()`
/// (`pipeline.hpp`), which resolve the schema from the document's
/// directive/sibling and validate. The raw helpers below exist for
/// schema files (which never take directives), tests, writer roundtrips,
/// and other cases that need the parsed tree without validation.
///
/// All functions store the source in `map` (which must outlive the
/// returned value) and report failures as a single `diagnostic`.
namespace orchard::dot {

/// \brief Parses an already-stored source file.
///
/// Lexes and parses `map.get(id)`; the map must already contain the file.
///
/// \param map Source map holding the file (must outlive the result).
/// \param id File to parse.
/// \returns The table root, or the first lexer/parser error.
[[nodiscard]] std::expected<value, diagnostic>
parse_source(const source_map &map, file_id id);

/// \brief Stores `text` under `name` in `map`, then parses it.
///
/// \param map Source map the text is moved into (must outlive the result).
/// \param name Display name recorded for diagnostics.
/// \param text Document text to parse.
/// \returns The table root, or the I/O / parse error.
[[nodiscard]] std::expected<value, diagnostic>
parse_string(source_map &map, std::string name, std::string text);

/// \brief Reads and parses the `.orchard` file at `path`.
///
/// The extension must be exactly `.orchard` (`not_orchard_file` otherwise).
/// The file text is stored in `map` under `path.string()`. No directive
/// resolution or validation is performed; for documents use `load()`.
///
/// \param map Source map the file is stored in (must outlive the result).
/// \param path File to read and parse.
/// \returns The table root, or the I/O / parse error.
[[nodiscard]] std::expected<value, diagnostic> load_path(source_map &map,
                                                         const file_path &path);

} // namespace orchard::dot
