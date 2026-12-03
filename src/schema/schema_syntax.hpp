#pragma once

// Internal: parses schema-declaration syntax (`name: type` fields with
// `?` for optional) into the document value shape consumed by the schema
// builder. This header lives under src/ and is never installed; do not
// include it from public headers.

#include <expected>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/model/value.hpp>
#include <orchard/dot/syntax/lexer.hpp>
#include <span>

namespace orchard::dot::detail {

[[nodiscard]] std::expected<value, diagnostic>
parse_schema_value(std::span<const token> tokens);

} // namespace orchard::dot::detail
