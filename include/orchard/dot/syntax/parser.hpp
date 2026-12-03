#pragma once

#include <expected>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/model/value.hpp>
#include <orchard/dot/syntax/directive.hpp>
#include <orchard/dot/syntax/lexer.hpp>
#include <span>

namespace orchard::dot {

inline constexpr int max_nesting_depth = 128;

// A parsed document: the data-model root plus the top-of-file
// schema-resolution directive (if any). Directives never appear in `root`.
struct document {
  value root;
  schema_directive directive;
};

[[nodiscard]] std::expected<value, diagnostic>
parse(std::span<const token> tokens);

[[nodiscard]] std::expected<document, diagnostic>
parse_document(std::span<const token> tokens);

} // namespace orchard::dot
