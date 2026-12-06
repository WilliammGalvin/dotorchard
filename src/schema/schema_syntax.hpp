#pragma once

// Internal: parses schema-declaration syntax (flat `name: type` fields with
// `?` for optional, top-level `pub` markers, `@type` aliases, `@enum`
// declarations, and `@import` statements) into the document value shape
// consumed by the schema builder, plus the list of imports for the resolver.
// This header lives under src/ and is never installed; do not include it
// from public headers.

#include <expected>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/model/value.hpp>
#include <orchard/dot/schema/schema.hpp>
#include <orchard/dot/syntax/lexer.hpp>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace orchard::dot::detail {

/// \brief Internal marker key for an `@type` alias declaration.
///
/// The value is a `true` bool in the declaration's definition table. A
/// source-level identifier can never spell it (`$` is not an identifier
/// character), so it cannot collide with a user key.
inline constexpr std::string_view schema_alias_marker = "$alias";

/// \brief Internal marker key for an `@enum` declaration.
///
/// Counterpart to `schema_alias_marker`.
inline constexpr std::string_view schema_enum_marker = "$enum";

/// \brief One `@import` statement in a schema file.
///
/// An empty `names` list is a full import (`@import "path";`); otherwise it
/// is a selective import (`@import { a, b } from "path";`), where every name
/// must be a public top-level field, alias, or enum of the target schema.
struct schema_import {
  /// \brief Decoded schema path (resolved relative to the importing file).
  std::string path;
  /// \brief Requested field names; empty for a full import.
  std::vector<std::string> names;
  /// \brief Span of each requested name, parallel to `names`.
  std::vector<source_span> name_spans;
  /// \brief Whole-statement span, for diagnostics.
  source_span span{};
  /// \brief Imported-path span, for diagnostics.
  source_span path_span{};
};

/// \brief A parsed schema file: raw top-level members plus its imports.
///
/// The root value holds field definitions, alias (`@type`) and enum
/// (`@enum`) declarations, and file-level constraints (`allow_unknown`)
/// directly — there is no `fields` wrapper. Alias and enum declarations
/// carry the internal `schema_alias_marker` / `schema_enum_marker` flags;
/// `pub` markers survive as `"pub" = true` entries in top-level
/// definitions. The resolver expands aliases/enums and strips markers after
/// merging.
struct parsed_schema {
  /// \brief Table of top-level members (field definitions + constraints).
  value root;
  /// \brief Import statements, in source order.
  std::vector<schema_import> imports;
};

[[nodiscard]] std::expected<parsed_schema, diagnostic>
parse_schema_value(std::span<const token> tokens);

} // namespace orchard::dot::detail
