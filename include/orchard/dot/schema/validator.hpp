#pragma once

#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/model/value.hpp>
#include <orchard/dot/schema/schema.hpp>

/// \file validator.hpp
/// \brief Schema application: `apply_defaults()` and `validate()`.
///
/// These are the two lower-level steps behind `load()`. First
/// `apply_defaults()` inserts schema `default` values for missing fields
/// (recursively through tables and lists of tables); then `validate()`
/// checks the resulting document and returns every violation found.
///
/// Quick example:
/// \code
/// auto s = load_schema(map, "cherry.schema.orchard");
/// auto doc = load_path(map, "cherry.orchard");
/// apply_defaults(*doc, *s);
/// if (auto errors = validate(*doc, *s); has_errors(errors))
///   std::cerr << render_all(errors, map);
/// \endcode
namespace orchard::dot {

/// \brief Inserts schema defaults for missing fields, recursively.
///
/// Walks `doc` alongside `s`: whenever a field with a `default_value` is
/// absent, the default is inserted. Recursion descends into present tables
/// and into each item of lists whose element type is `table` with nested
/// `fields`. Existing values are never overwritten, and unknown keys are
/// left untouched.
///
/// \param doc Document to fill in (modified in place).
/// \param s Schema whose defaults to apply.
void apply_defaults(value &doc, const schema &s);

/// \brief Validates a document against a schema, returning all violations.
///
/// Checks types (`type_mismatch`), required keys (`missing_key`), unknown
/// keys (`unknown_key` unless `allow_unknown`), ranges, lengths, sizes,
/// uniqueness, `one_of`, and nested tables/lists-of-tables. Warnings are
/// not currently produced; use `has_errors()` to decide failure.
///
/// \param doc Document to check (defaults should already be applied).
/// \param s Schema to check against.
/// \returns Every violation found; empty when the document is valid.
[[nodiscard]] diagnostics validate(const value &doc, const schema &s);

} // namespace orchard::dot
