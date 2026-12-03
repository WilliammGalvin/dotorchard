#pragma once

#include <expected>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/base/file_io.hpp>
#include <orchard/dot/base/source_file.hpp>
#include <orchard/dot/load.hpp>
#include <orchard/dot/model/convert.hpp>
#include <orchard/dot/model/value.hpp>
#include <orchard/dot/schema/schema.hpp>
#include <orchard/dot/schema/validator.hpp>
#include <string>
#include <utility>

namespace orchard::dot {

// Loads a schema and document, applies defaults, validates, and returns the
// verified document.
[[nodiscard]] std::expected<value, diagnostics>
load_verified(source_map &map, const file_path &document,
              const file_path &schema_path);

// Same as load_verified, followed by typed conversion through from_value<T>.
template <class T>
[[nodiscard]] std::expected<T, diagnostics>
load_model(source_map &map, const file_path &document,
           const file_path &schema_path) {
  auto doc = load_verified(map, document, schema_path);
  if (!doc)
    return std::unexpected(std::move(doc.error()));

  auto model = from_value<T>(*doc);
  if (!model)
    return std::unexpected(diagnostics{std::move(model.error())});

  return std::move(*model);
}

// Same as load_model, but uses from_value_all so conversions can report
// multiple errors.
template <class T>
[[nodiscard]] std::expected<T, diagnostics>
load_model_all(source_map &map, const file_path &document,
               const file_path &schema_path) {
  auto doc = load_verified(map, document, schema_path);
  if (!doc)
    return std::unexpected(std::move(doc.error()));

  auto model = from_value_all<T>(*doc);
  if (!model)
    return std::unexpected(std::move(model.error()));

  return std::move(*model);
}

// Auto-resolving loader: parses the document, resolves its schema from the
// top-of-file directive (or the sibling `<stem>.schema.orchard` convention
// when there is no directive), applies defaults, validates, and returns the
// verified document.
//
// Resolution order:
// - `@schema "path"`: the schema at that path, resolved relative to the
//   document file's directory.
// - `@no-schema`: no validation; the parsed value is returned as-is.
// - `@contained`: the schema is embedded in a top-level `schema { ... }`
//   table, which is stripped before validation.
// - no directive: the sibling `<stem>.schema.orchard` next to the document
//   when one exists, otherwise a `missing_schema` diagnostic (fail-closed).
[[nodiscard]] std::expected<value, diagnostics>
load_auto(source_map &map, const file_path &document);

// String overload of load_auto. `@schema` paths resolve against the current
// working directory and the sibling default is unavailable, so a document
// without a directive fails with `missing_schema`.
[[nodiscard]] std::expected<value, diagnostics>
load_auto(source_map &map, std::string name, std::string text);

} // namespace orchard::dot
