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

} // namespace orchard::dot
