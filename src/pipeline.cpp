#include <orchard/dot/pipeline.hpp>
#include <orchard/dot/load.hpp>
#include <orchard/dot/schema/schema.hpp>
#include <orchard/dot/schema/validator.hpp>
#include <utility>

namespace orchard::dot {

std::expected<value, diagnostics>
load_verified(source_map &map, const file_path &document,
              const file_path &schema_path) {
  auto loaded_schema = load_schema(map, schema_path);
  if (!loaded_schema)
    return std::unexpected(std::move(loaded_schema.error()));

  auto doc = load_path(map, document);
  if (!doc)
    return std::unexpected(diagnostics{std::move(doc.error())});

  apply_defaults(*doc, *loaded_schema);

  auto errors = validate(*doc, *loaded_schema);
  if (has_errors(errors))
    return std::unexpected(std::move(errors));

  return std::move(*doc);
}

} // namespace orchard::dot
