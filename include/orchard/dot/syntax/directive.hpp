#pragma once

#include <cstdint>
#include <orchard/dot/base/span.hpp>
#include <string>

/// \file directive.hpp
/// \brief Top-of-file schema-resolution directive (`@schema`, ...).
///
/// The directive is part of the document preamble, not the data model: it
/// never appears in the parsed `value`. At most one directive may appear
/// per file, before any content, preceded only by whitespace and `#`
/// comments. Schema files themselves never take directives.
///
/// Tags that are not one of the primitive directives are preserved as
/// `schema_directive_kind::custom`; the library does no linking for them.
/// A host compares `schema_directive::tag` with a string and supplies the
/// schema, either through `custom_directive_resolver` or its own pipeline.
namespace orchard::dot {

/// \brief Which schema-resolution preamble a document carries.
///
/// Resolved by `load()`: `schema_path` loads the referenced file,
/// `no_schema` skips validation, `contained` uses the embedded top-level
/// `schema { ... }` block, `custom` is deferred to the host, and `none`
/// falls back to the sibling `<stem>.schema.orchard` convention
/// (fail-closed when absent).
enum class schema_directive_kind : std::uint8_t {
  /// \brief No directive; use the sibling default or fail with `missing_schema`.
  none,
  /// \brief `@schema "path"`: validate against that file (relative to the document).
  schema_path,
  /// \brief `@no-schema`: explicit opt-out; return the parsed value as-is.
  no_schema,
  /// \brief `@contained`: schema is embedded in a top-level `schema { ... }` block.
  contained,
  /// \brief Host-defined tag such as `@cherry`; resolved by the caller.
  custom,
};

/// \brief Parsed top-of-file directive plus its location.
///
/// Produced by the lexer/parser as `document::directive`; consumed by
/// `load()`. For `schema_path`, `path` holds the raw quoted string
/// (resolved relative to the document's directory, or the working
/// directory for string loads). For `custom`, `tag` holds the text after
/// `@` (for example `"cherry"`).
struct schema_directive {
  /// \brief Which directive was present (`none` when absent).
  schema_directive_kind kind{schema_directive_kind::none};
  /// \brief Raw schema path for `schema_path`; empty otherwise.
  std::string path;
  /// \brief Host-defined tag for `custom` (without the leading `@`).
  std::string tag;
  /// \brief Location of the directive token, for diagnostics.
  source_span span{};
};

} // namespace orchard::dot
