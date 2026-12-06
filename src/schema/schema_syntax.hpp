#pragma once

// Internal: parses schema-declaration syntax (flat `name: type` fields with
// `?` for optional, top-level `pub` markers, and `@import` statements) into
// the document value shape consumed by the schema builder, plus the list of
// imports for the resolver. This header lives under src/ and is never
// installed; do not include it from public headers.

#include <expected>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/model/value.hpp>
#include <orchard/dot/schema/schema.hpp>
#include <orchard/dot/syntax/lexer.hpp>
#include <span>
#include <string>
#include <vector>

namespace orchard::dot::detail {

/// \brief One `@import` statement in a schema file.
///
/// An empty `names` list is a full import (`@import "path";`); otherwise it
/// is a selective import (`@import { a, b } from "path";`), where every name
/// must be a public top-level field of the target schema.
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
/// The root value holds field definitions and file-level constraints
/// (`allow_unknown`) directly — there is no `fields` wrapper. `pub`
/// markers survive as `"pub" = true` entries in top-level definitions;
/// the resolver strips them after merging.
struct parsed_schema {
  /// \brief Table of top-level members (field definitions + constraints).
  value root;
  /// \brief Import statements, in source order.
  std::vector<schema_import> imports;
};

[[nodiscard]] std::expected<parsed_schema, diagnostic>
parse_schema_value(std::span<const token> tokens);

} // namespace orchard::dot::detail
