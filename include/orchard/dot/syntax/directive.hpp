#pragma once

#include <cstdint>
#include <orchard/dot/base/span.hpp>
#include <string>

namespace orchard::dot {

// Top-of-file schema-resolution directive. Directives are part of the
// document preamble, not the data model: they never appear in the parsed
// value. At most one directive may appear per file, before any content.
enum class schema_directive_kind : std::uint8_t {
  none,
  schema_path,
  no_schema,
  contained,
};

struct schema_directive {
  schema_directive_kind kind{schema_directive_kind::none};
  std::string path;
  source_span span{};
};

} // namespace orchard::dot
