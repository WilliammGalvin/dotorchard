#pragma once

// Internal: parses schema-declaration syntax (`name: type` fields with
// `?` for optional) into the document value shape consumed by the schema
// builder. This header lives under src/ and is never installed; do not
// include it from public headers.

#include <expected>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/model/value.hpp>
#include <orchard/dot/schema/schema.hpp>
#include <orchard/dot/syntax/lexer.hpp>
#include <span>

namespace orchard::dot::detail {

[[nodiscard]] std::expected<value, diagnostic>
parse_schema_value(std::span<const token> tokens);

// Builds a schema from an already-parsed schema value (the shape produced
// by parse_schema_value). Used for `@contained` documents, whose embedded
// `schema { ... }` block is lexed with the document but parsed as schema
// syntax after token-level extraction.
[[nodiscard]] std::expected<schema, diagnostics>
build_schema_from_value(value doc);

} // namespace orchard::dot::detail
