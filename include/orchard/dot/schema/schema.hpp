#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/base/file_io.hpp>
#include <orchard/dot/base/source_file.hpp>
#include <orchard/dot/base/span.hpp>
#include <orchard/dot/model/value.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace orchard::dot {

enum class schema_type : std::uint8_t {
  string,
  integer,
  floating,
  number,
  boolean,
  list,
  table,
  any,
};

[[nodiscard]] std::string_view schema_type_name(schema_type type) noexcept;

[[nodiscard]] std::optional<schema_type>
parse_schema_type(std::string_view name) noexcept;

[[nodiscard]] bool matches(schema_type schema, value_type value) noexcept;

struct field_schema {
  std::string name;
  schema_type type{schema_type::string};
  bool required{false};
  bool allow_unknown{false};
  std::optional<value> default_value;
  std::optional<value> min;
  std::optional<value> max;
  std::optional<std::int64_t> min_length;
  std::optional<std::int64_t> max_length;
  std::optional<std::int64_t> min_items;
  std::optional<std::int64_t> max_items;
  bool unique{false};
  std::optional<schema_type> element_type;
  std::vector<value> one_of;
  std::vector<field_schema> fields;
  source_span span{};
};

[[nodiscard]] inline const field_schema *
find_field(const std::vector<field_schema> &fields,
           std::string_view name) noexcept {
  for (const auto &field : fields) {
    if (field.name == name)
      return &field;
  }

  return nullptr;
}

class schema {
public:
  schema() = default;

  explicit schema(std::vector<field_schema> fields, bool allow_unknown = false,
                  source_span span = {})
      : _fields(std::move(fields)), _allow_unknown(allow_unknown), _span(span) {}

  [[nodiscard]] const std::vector<field_schema> &fields() const noexcept {
    return _fields;
  }

  [[nodiscard]] const field_schema *find(std::string_view name) const noexcept {
    return find_field(_fields, name);
  }

  [[nodiscard]] bool allow_unknown() const noexcept { return _allow_unknown; }

  [[nodiscard]] source_span span() const noexcept { return _span; }

private:
  std::vector<field_schema> _fields;
  bool _allow_unknown{false};
  source_span _span{};
};

[[nodiscard]] std::expected<schema, diagnostics>
parse_schema(source_map &map, std::string name, std::string text);

[[nodiscard]] std::expected<schema, diagnostics>
load_schema(source_map &map, const file_path &path);

} // namespace orchard::dot
