#pragma once

#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/model/value.hpp>
#include <orchard/dot/schema/schema.hpp>

namespace orchard::dot {

// Inserts schema defaults for missing fields, recursively through tables.
void apply_defaults(value &doc, const schema &s);

// Validates a document against a schema, returning all errors found.
[[nodiscard]] diagnostics validate(const value &doc, const schema &s);

} // namespace orchard::dot
