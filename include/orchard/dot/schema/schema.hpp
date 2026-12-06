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

/// \file schema.hpp
/// \brief Schema model (`schema`, `field_schema`) and schema loading.
///
/// Schemas are ordinary `.orchard` files rooted at a `fields` table where
/// each member is declared `name: type` (or `name: type?` for optional)
/// followed by an optional `{ ... }` block of constraints (`default`,
/// `min`/`max`, `min_length`/`max_length`, `min_items`/`max_items`,
/// `unique`, `of`, `one_of`, nested `fields`, `allow_unknown`).
/// Supported types are `string`, `int`, `float`, `number`, `bool`, `list`,
/// `table`, `any`, and `timestamp`.
///
/// Top-level `@type NAME BASE [constraints]` declares a reusable alias and
/// `@enum NAME { member, ... }` declares a string enum (desugared to
/// `string` + `one_of`). Prefix either with `pub` to make it importable.
///
/// Load a schema with `load_schema()` (file) or `parse_schema()` (text),
/// then `apply_defaults()` + `validate()`, or use the one-step
/// `load()` / `load_model<T>()` pipeline.
namespace orchard::dot {

/// \brief Declared type of one schema field.
///
/// `number` accepts either an integer or a float; `any` accepts every value
/// type. Document `integer`/`floating` remain distinct under `number` — both
/// pass, but no coercion happens.
enum class schema_type : std::uint8_t {
  /// \brief UTF-8 string.
  string,
  /// \brief 64-bit signed integer only.
  integer,
  /// \brief Floating point only (ints do not count).
  floating,
  /// \brief Either an integer or a float.
  number,
  /// \brief `true` / `false`.
  boolean,
  /// \brief List; element type optionally constrained with `of`.
  list,
  /// \brief Table; members constrained with nested `fields`.
  table,
  /// \brief Any value type (constraints still apply when given).
  any,
  /// \brief RFC 3339 date-time, stored as a string.
  timestamp,
};

/// \brief Returns the schema-language name (`"string"`, `"int"`, ...).
///
/// Note the on-disk spellings: `"int"` for `integer`, `"float"` for
/// `floating`, `"bool"` for `boolean`; the rest spell their name.
[[nodiscard]] std::string_view schema_type_name(schema_type type) noexcept;

/// \brief Parses a schema-language type name.
///
/// \brief Parses a schema-language type name.
///
/// Accepts `"string"`, `"int"`, `"float"`, `"number"`, `"bool"`, `"list"`,
/// `"table"`, `"any"`, and `"timestamp"`.
///
/// \param name Candidate type name.
/// \returns The matching `schema_type`, or nullopt when unknown.
[[nodiscard]] std::optional<schema_type>
parse_schema_type(std::string_view name) noexcept;

/// \brief Returns true when a document value of type `value` satisfies the
/// schema type `schema` (before constraint checks).
///
/// `number` matches both integer and float; `any` matches everything;
/// all other schema types match exactly their document counterpart.
[[nodiscard]] bool matches(schema_type schema, value_type value) noexcept;

/// \brief Constraints for one declared field (or one list element shape).
///
/// A field is declared `name: type` (required) or `name: type?` (optional),
/// followed by an optional constraint block. All constraint members are
/// optional; which apply depends on `type` (e.g. `min`/`max` for numbers,
/// `min_length`/`max_length` for strings, `min_items`/`max_items`/`unique`
/// for lists, `fields` for tables and lists-of-tables).
struct field_schema {
  /// \brief Field name as declared (empty for synthetic element shapes).
  std::string name;
  /// \brief Declared type of the field.
  schema_type type{schema_type::string};
  /// \brief True for `name: type` (must be present); false for `name: type?`.
  bool required{false};
  /// \brief True when undeclared sibling keys are accepted in this scope.
  bool allow_unknown{false};
  /// \brief Value inserted by `apply_defaults()` when the key is missing.
  std::optional<value> default_value;
  /// \brief Inclusive lower bound for numeric fields.
  std::optional<value> min;
  /// \brief Inclusive upper bound for numeric fields.
  std::optional<value> max;
  /// \brief Minimum string length in bytes (timestamps included).
  std::optional<std::int64_t> min_length;
  /// \brief Maximum string length in bytes (timestamps included).
  std::optional<std::int64_t> max_length;
  /// \brief Minimum list size.
  std::optional<std::int64_t> min_items;
  /// \brief Maximum list size.
  std::optional<std::int64_t> max_items;
  /// \brief When true, list items must all be distinct.
  bool unique{false};
  /// \brief Element type for `list` fields (`of = "table"` etc.).
  std::optional<schema_type> element_type;
  /// \brief Allowed exact values; a non-empty list restricts the field to these.
  std::vector<value> one_of;
  /// \brief Nested declarations for `table` fields and lists of tables.
  std::vector<field_schema> fields;
  /// \brief Location of the declaration, for error reporting.
  source_span span{};
};

/// \brief Finds a named field in a field list, or null when absent.
///
/// Linear search; field lists are small.
///
/// \param fields List to search (e.g. `schema::fields()`).
/// \param name Field name to find.
/// \returns Pointer into `fields`, or nullptr.
[[nodiscard]] inline const field_schema *
find_field(const std::vector<field_schema> &fields,
           std::string_view name) noexcept {
  for (const auto &field : fields) {
    if (field.name == name)
      return &field;
  }

  return nullptr;
}

/// \brief A validated, ready-to-use schema: top-level fields plus options.
///
/// A schema is the root `fields { ... }` table of a schema document.
/// Obtain one from `load_schema()` / `parse_schema()`, then pass it to
/// `apply_defaults()` and `validate()`, or to the `load()` /
/// `load_model<T>()` pipeline.
class schema {
public:
  /// \brief Creates an empty schema (no fields; everything unknown).
  schema() = default;

  /// \brief Creates a schema from already-parsed fields.
  ///
  /// \param fields Top-level field declarations.
  /// \param allow_unknown True to accept undeclared top-level keys.
  /// \param span Location of the schema root, for diagnostics.
  explicit schema(std::vector<field_schema> fields, bool allow_unknown = false,
                  source_span span = {})
      : _fields(std::move(fields)), _allow_unknown(allow_unknown), _span(span) {}

  /// \brief Returns the top-level field declarations in source order.
  [[nodiscard]] const std::vector<field_schema> &fields() const noexcept {
    return _fields;
  }

  /// \brief Finds a top-level field by name, or null when undeclared.
  [[nodiscard]] const field_schema *find(std::string_view name) const noexcept {
    return find_field(_fields, name);
  }

  /// \brief Returns true when undeclared top-level keys are accepted.
  [[nodiscard]] bool allow_unknown() const noexcept { return _allow_unknown; }

  /// \brief Returns the location of the schema root.
  [[nodiscard]] source_span span() const noexcept { return _span; }

private:
  std::vector<field_schema> _fields;
  bool _allow_unknown{false};
  source_span _span{};
};

/// \brief Parses schema text into a `schema`.
///
/// The text must be a schema document (`fields { ... }` at top level).
/// Malformed or inconsistent schemas are returned as `diagnostics` with
/// `invalid_schema` (and related) codes pointing into `map`.
///
/// \param map Source map the text is stored in (must outlive the result).
/// \param name Display name recorded for the stored source.
/// \param text Schema document text (moved into the map).
/// \returns The parsed schema, or all schema errors found.
[[nodiscard]] std::expected<schema, diagnostics>
parse_schema(source_map &map, std::string name, std::string text);

/// \brief Loads and parses the schema file at `path`.
///
/// The path must end in `.orchard`; schema files never take directives.
///
/// \param map Source map the file is stored in (must outlive the result).
/// \param path Schema file to read and parse.
/// \returns The parsed schema, or I/O plus schema errors.
[[nodiscard]] std::expected<schema, diagnostics>
load_schema(source_map &map, const file_path &path);

} // namespace orchard::dot
