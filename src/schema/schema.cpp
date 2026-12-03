#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <orchard/dot/load.hpp>
#include <orchard/dot/schema/schema.hpp>
#include <orchard/dot/syntax/lexer.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "schema/schema_syntax.hpp"

namespace orchard::dot {

namespace {

constexpr int max_schema_depth = 64;

void invalid(diagnostics &errors, source_span span, std::string message) {
  errors.push_back(
      make_error(diag_code::invalid_schema, span, std::move(message)));
}

source_span span_of(const entry &e) {
  return e.key_span.has_file() ? e.key_span : e.val.span();
}

std::string field_label(std::string_view name) {
  return "field '" + std::string(name) + "'";
}

bool is_numeric(schema_type type) {
  return type == schema_type::integer || type == schema_type::floating ||
         type == schema_type::number;
}

bool is_scalar(schema_type type) {
  return type != schema_type::list && type != schema_type::table;
}

bool is_table_like(const field_schema &field) {
  return field.type == schema_type::table ||
         (field.type == schema_type::list &&
          field.element_type == schema_type::table);
}

bool as_double(const value &v, double &out) {
  if (const auto *f = v.as_float()) {
    out = *f;
    return true;
  }

  if (const auto *i = v.as_int()) {
    out = static_cast<double>(*i);
    return true;
  }

  return false;
}

std::optional<std::string> check_number_shape(const value &v,
                                              const field_schema &field) {
  if (const auto *number = v.as_int()) {
    if (field.min) {
      if (const auto *min = field.min->as_int()) {
        if (*number < *min)
          return "is below minimum " + std::to_string(*min);
      } else if (const auto *min = field.min->as_float()) {
        if (static_cast<double>(*number) < *min)
          return "is below minimum " + std::to_string(*min);
      }
    }

    if (field.max) {
      if (const auto *max = field.max->as_int()) {
        if (*number > *max)
          return "is above maximum " + std::to_string(*max);
      } else if (const auto *max = field.max->as_float()) {
        if (static_cast<double>(*number) > *max)
          return "is above maximum " + std::to_string(*max);
      }
    }

    return std::nullopt;
  }

  if (const auto *number = v.as_float()) {
    double min = 0.0;
    double max = 0.0;

    if (field.min && as_double(*field.min, min) && *number < min)
      return "is below minimum " + std::to_string(min);

    if (field.max && as_double(*field.max, max) && *number > max)
      return "is above maximum " + std::to_string(max);
  }

  return std::nullopt;
}

bool known_schema_key(std::string_view key) {
  constexpr std::string_view allowed[] = {
      "type",       "required",  "default",   "min",       "max",
      "min_length", "max_length", "min_items", "max_items", "unique",
      "of",         "one_of",    "fields",    "allow_unknown",
  };

  for (const auto key_name : allowed) {
    if (key_name == key)
      return true;
  }

  return false;
}

std::optional<std::int64_t>
read_constraint_int(const table &definition, std::string_view key,
                    std::string_view field_name, diagnostics &errors) {
  const value *v = definition.get(key);
  if (!v)
    return std::nullopt;

  if (const auto *number = v->as_int()) {
    if (*number < 0) {
      invalid(errors, v->span(),
              field_label(field_name) + " '" + std::string(key) +
                  "' must be non-negative");
      return std::nullopt;
    }

    return *number;
  }

  invalid(errors, v->span(),
          field_label(field_name) + " '" + std::string(key) +
              "' must be an int");
  return std::nullopt;
}

bool has_duplicates(const value_list &items) {
  for (std::size_t i = 0; i < items.size(); ++i) {
    for (std::size_t j = i + 1; j < items.size(); ++j) {
      if (items[i] == items[j])
        return true;
    }
  }

  return false;
}

std::optional<std::string> check_scalar_shape(const value &v,
                                              const field_schema &field) {
  if (!matches(field.type, v.kind())) {
    return "expected " + std::string(schema_type_name(field.type)) +
           ", found " + std::string(type_name(v.kind()));
  }

  if (field.type == schema_type::string) {
    const auto length = static_cast<std::int64_t>(v.as_string()->size());

    if (field.min_length && length < *field.min_length)
      return "is shorter than minimum length " +
             std::to_string(*field.min_length);

    if (field.max_length && length > *field.max_length)
      return "is longer than maximum length " +
             std::to_string(*field.max_length);
  }

  if (field.type == schema_type::number)
    return check_number_shape(v, field);

  if (field.type == schema_type::integer) {
    const auto number = *v.as_int();

    if (field.min) {
      if (const auto *min = field.min->as_int(); min && number < *min)
        return "is below minimum " + std::to_string(*min);
    }

    if (field.max) {
      if (const auto *max = field.max->as_int(); max && number > *max)
        return "is above maximum " + std::to_string(*max);
    }
  }

  if (field.type == schema_type::floating) {
    const auto number = *v.as_float();
    double min = 0.0;
    double max = 0.0;

    if (field.min && as_double(*field.min, min) && number < min)
      return "is below minimum " + std::to_string(min);

    if (field.max && as_double(*field.max, max) && number > max)
      return "is above maximum " + std::to_string(max);
  }

  return std::nullopt;
}

std::optional<std::string> check_value_shape(const value &v,
                                             const field_schema &field) {
  if (!matches(field.type, v.kind())) {
    return "expected " + std::string(schema_type_name(field.type)) +
           ", found " + std::string(type_name(v.kind()));
  }

  if (field.type == schema_type::list) {
    const auto *items = v.as_list();
    if (!items)
      return "expected list";

    const auto count = static_cast<std::int64_t>(items->size());

    if (field.min_items && count < *field.min_items)
      return "has fewer than minimum items " +
             std::to_string(*field.min_items);

    if (field.max_items && count > *field.max_items)
      return "has more than maximum items " +
             std::to_string(*field.max_items);

    if (field.unique && has_duplicates(*items))
      return "contains duplicate items";

    if (field.element_type) {
      for (std::size_t i = 0; i < items->size(); ++i) {
        field_schema element;
        element.name = field.name;
        element.type = *field.element_type;
        const auto why = check_scalar_shape((*items)[i], element);
        if (why)
          return "list item " + std::to_string(i) + " " + *why;
      }
    }

    return std::nullopt;
  }

  if (field.type == schema_type::table)
    return std::nullopt;

  return check_scalar_shape(v, field);
}

bool contains_value(const std::vector<value> &values, const value &needle) {
  return std::ranges::any_of(values,
                             [&](const value &v) { return v == needle; });
}

std::optional<field_schema>
build_field(std::string name, source_span span, const table &definition,
            diagnostics &errors, int depth);

std::vector<field_schema> build_fields(const table &definitions,
                                       diagnostics &errors, int depth) {
  std::vector<field_schema> fields;

  if (depth > max_schema_depth) {
    invalid(errors, no_span, "schema nesting is too deep");
    return fields;
  }

  for (const auto &entry : definitions) {
    const auto *definition = entry.val.as_table();
    if (!definition) {
      invalid(errors, entry.val.span(),
              field_label(entry.key) + " definition must be a table");
      continue;
    }

    auto field = build_field(entry.key, span_of(entry), *definition, errors,
                             depth);
    if (field)
      fields.push_back(std::move(*field));
  }

  return fields;
}

std::optional<field_schema>
build_field(std::string name, source_span span, const table &definition,
            diagnostics &errors, int depth) {
  field_schema field;
  field.name = std::move(name);
  field.span = span;

  for (const auto &entry : definition) {
    if (!known_schema_key(entry.key)) {
      invalid(errors, span_of(entry),
              field_label(field.name) + " has unknown key '" + entry.key +
                  "'");
    }
  }

  const value *type_value = definition.get("type");
  if (!type_value) {
    invalid(errors, span, field_label(field.name) + " requires a 'type'");
    return std::nullopt;
  }

  const auto *type_text = type_value->as_string();
  if (!type_text) {
    invalid(errors, type_value->span(),
            field_label(field.name) + " 'type' must be a string");
    return std::nullopt;
  }

  const auto type = parse_schema_type(*type_text);
  if (!type) {
    invalid(errors, type_value->span(),
            field_label(field.name) + " has unknown type '" + *type_text +
                "'");
    return std::nullopt;
  }

  field.type = *type;

  if (const value *required = definition.get("required")) {
    if (const auto *value = required->as_bool()) {
      field.required = *value;
    } else {
      invalid(errors, required->span(),
              field_label(field.name) + " 'required' must be a bool");
    }
  }

  if (const value *allow_unknown = definition.get("allow_unknown")) {
    if (const auto *value = allow_unknown->as_bool()) {
      field.allow_unknown = *value;
    } else {
      invalid(errors, allow_unknown->span(),
              field_label(field.name) + " 'allow_unknown' must be a bool");
    }
  }

  if (const value *default_value = definition.get("default"))
    field.default_value = *default_value;

  if (const value *min = definition.get("min"))
    field.min = *min;

  if (const value *max = definition.get("max"))
    field.max = *max;

  if ((field.min || field.max) && !is_numeric(field.type)) {
    invalid(errors, span,
            field_label(field.name) +
                " 'min' and 'max' are only valid for numeric fields");
  }

  if (field.type == schema_type::integer) {
    if (field.min && !field.min->as_int())
      invalid(errors, field.min->span(),
              field_label(field.name) + " 'min' must be an int");

    if (field.max && !field.max->as_int())
      invalid(errors, field.max->span(),
              field_label(field.name) + " 'max' must be an int");

    if (field.min && field.max) {
      if (const auto *min = field.min->as_int()) {
        if (const auto *max = field.max->as_int(); max && *min > *max) {
          invalid(errors, span,
                  field_label(field.name) + " has min greater than max");
        }
      }
    }
  }

  if (field.type == schema_type::floating) {
    double min = 0.0;
    double max = 0.0;
    const bool has_min = field.min && as_double(*field.min, min);
    const bool has_max = field.max && as_double(*field.max, max);

    if (field.min && !has_min)
      invalid(errors, field.min->span(),
              field_label(field.name) + " 'min' must be numeric");

    if (field.max && !has_max)
      invalid(errors, field.max->span(),
              field_label(field.name) + " 'max' must be numeric");

    if (has_min && has_max && min > max)
      invalid(errors, span,
              field_label(field.name) + " has min greater than max");
  }

  if (field.type == schema_type::number) {
    double min = 0.0;
    double max = 0.0;
    const bool has_min = field.min && as_double(*field.min, min);
    const bool has_max = field.max && as_double(*field.max, max);

    if (field.min && !has_min)
      invalid(errors, field.min->span(),
              field_label(field.name) + " 'min' must be numeric");

    if (field.max && !has_max)
      invalid(errors, field.max->span(),
              field_label(field.name) + " 'max' must be numeric");

    if (has_min && has_max && min > max)
      invalid(errors, span,
              field_label(field.name) + " has min greater than max");
  }

  field.min_length =
      read_constraint_int(definition, "min_length", field.name, errors);
  field.max_length =
      read_constraint_int(definition, "max_length", field.name, errors);
  field.min_items =
      read_constraint_int(definition, "min_items", field.name, errors);
  field.max_items =
      read_constraint_int(definition, "max_items", field.name, errors);

  if ((field.min_length || field.max_length) &&
      field.type != schema_type::string) {
    invalid(errors, span,
            field_label(field.name) +
                " 'min_length' and 'max_length' are only valid for strings");
  }

  if ((field.min_items || field.max_items) &&
      field.type != schema_type::list) {
    invalid(errors, span,
            field_label(field.name) +
                " 'min_items' and 'max_items' are only valid for lists");
  }

  if (field.min_length && field.max_length &&
      *field.min_length > *field.max_length) {
    invalid(errors, span,
            field_label(field.name) +
                " has min_length greater than max_length");
  }

  if (field.min_items && field.max_items &&
      *field.min_items > *field.max_items) {
    invalid(errors, span,
            field_label(field.name) + " has min_items greater than max_items");
  }

  if (const value *unique = definition.get("unique")) {
    if (const auto *enabled = unique->as_bool()) {
      field.unique = *enabled;
    } else {
      invalid(errors, unique->span(),
              field_label(field.name) + " 'unique' must be a bool");
    }

    if (field.type != schema_type::list) {
      invalid(errors, unique->span(),
              field_label(field.name) + " 'unique' is only valid for lists");
    }
  }

  if (const value *one_of = definition.get("one_of")) {
    const auto *allowed = one_of->as_list();
    if (!allowed) {
      invalid(errors, one_of->span(),
              field_label(field.name) + " 'one_of' must be a list");
    } else if (field.type == schema_type::list ||
               field.type == schema_type::table) {
      invalid(errors, one_of->span(),
              field_label(field.name) +
                  " 'one_of' is only valid for scalar fields");
    } else if (allowed->empty()) {
      invalid(errors, one_of->span(),
              field_label(field.name) + " 'one_of' must not be empty");
    } else {
      field.one_of = *allowed;
    }
  }

  if (const value *of = definition.get("of")) {
    if (field.type != schema_type::list) {
      invalid(errors, of->span(),
              field_label(field.name) + " 'of' is only valid for lists");
    } else {
      const auto *element_name = of->as_string();
      if (!element_name) {
        invalid(errors, of->span(),
                field_label(field.name) + " 'of' must be a type string");
      } else {
        const auto element_type = parse_schema_type(*element_name);
        if (!element_type) {
          invalid(errors, of->span(),
                  field_label(field.name) + " has unknown list type '" +
                      *element_name + "'");
        } else {
          field.element_type = *element_type;
        }
      }
    }
  }

  if (field.allow_unknown && !is_table_like(field)) {
    invalid(errors, span,
            field_label(field.name) +
                " 'allow_unknown' is only valid for table fields and lists "
                "of tables");
  }

  if (const value *fields = definition.get("fields")) {
    if (!is_table_like(field)) {
      invalid(errors, fields->span(),
              field_label(field.name) +
                  " nested fields are only valid for table fields and lists "
                  "of tables");
    } else if (const auto *nested = fields->as_table()) {
      field.fields = build_fields(*nested, errors, depth + 1);
    } else {
      invalid(errors, fields->span(),
              field_label(field.name) + " 'fields' must be a table");
    }
  } else if (field.type == schema_type::table) {
    invalid(errors, span,
            field_label(field.name) + " table fields require nested fields");
  } else if (field.type == schema_type::list &&
             field.element_type == schema_type::table) {
    invalid(errors, span,
            field_label(field.name) +
                " lists of tables require nested fields");
  }

  if (!field.one_of.empty()) {
    for (const auto &allowed : field.one_of) {
      if (const auto why = check_scalar_shape(allowed, field))
        invalid(errors, allowed.span(),
                field_label(field.name) + " 'one_of' value " + *why);
    }
  }

  if (field.default_value) {
    if (const auto why = check_value_shape(*field.default_value, field)) {
      invalid(errors, field.default_value->span(),
              field_label(field.name) + " default " + *why);
    } else if (is_scalar(field.type) && !field.one_of.empty() &&
               !contains_value(field.one_of, *field.default_value)) {
      invalid(errors, field.default_value->span(),
              field_label(field.name) +
                  " default is not one of the allowed values");
    }
  }

  return field;
}

std::optional<schema> build_schema(const value &v, diagnostics &errors) {
  const auto *root = v.as_table();
  if (!root) {
    invalid(errors, v.span(), "schema root must be a table");
    return std::nullopt;
  }

  constexpr std::string_view allowed[] = {"fields", "allow_unknown"};
  for (const auto &entry : *root) {
    bool known = false;
    for (const auto key : allowed) {
      if (key == entry.key) {
        known = true;
        break;
      }
    }

    if (!known) {
      invalid(errors, span_of(entry),
              "schema has unknown key '" + entry.key + "'");
    }
  }

  const value *fields_value = root->get("fields");
  if (!fields_value) {
    invalid(errors, v.span(), "schema requires a 'fields' table");
    return std::nullopt;
  }

  const auto *fields = fields_value->as_table();
  if (!fields) {
    invalid(errors, fields_value->span(), "schema 'fields' must be a table");
    return std::nullopt;
  }

  bool allow_unknown = false;
  if (const value *value = root->get("allow_unknown")) {
    if (const auto *b = value->as_bool()) {
      allow_unknown = *b;
    } else {
      invalid(errors, value->span(),
              "schema 'allow_unknown' must be a bool");
    }
  }

  return schema(build_fields(*fields, errors, 0), allow_unknown, v.span());
}

std::expected<schema, diagnostics> finish_schema(value doc,
                                                 diagnostics errors) {
  auto result = build_schema(doc, errors);
  if (!errors.empty())
    return std::unexpected(std::move(errors));

  if (!result)
    return std::unexpected(diagnostics{make_error(
        diag_code::invalid_schema, doc.span(), "invalid schema")});

  return std::move(*result);
}

} // namespace

std::string_view schema_type_name(schema_type type) noexcept {
  switch (type) {
  case schema_type::string:
    return "string";
  case schema_type::integer:
    return "int";
  case schema_type::floating:
    return "float";
  case schema_type::number:
    return "number";
  case schema_type::boolean:
    return "bool";
  case schema_type::list:
    return "list";
  case schema_type::table:
    return "table";
  case schema_type::any:
    return "any";
  }

  return "unknown";
}

std::optional<schema_type>
parse_schema_type(std::string_view name) noexcept {
  if (name == "string")
    return schema_type::string;

  if (name == "int" || name == "integer")
    return schema_type::integer;

  if (name == "float")
    return schema_type::floating;

  if (name == "number")
    return schema_type::number;

  if (name == "bool" || name == "boolean")
    return schema_type::boolean;

  if (name == "list")
    return schema_type::list;

  if (name == "table")
    return schema_type::table;

  if (name == "any")
    return schema_type::any;

  return std::nullopt;
}

bool matches(schema_type schema, value_type value) noexcept {
  switch (schema) {
  case schema_type::string:
    return value == value_type::string;
  case schema_type::integer:
    return value == value_type::integer;
  case schema_type::floating:
    return value == value_type::floating;
  case schema_type::number:
    return value == value_type::integer || value == value_type::floating;
  case schema_type::boolean:
    return value == value_type::boolean;
  case schema_type::list:
    return value == value_type::list;
  case schema_type::table:
    return value == value_type::table;
  case schema_type::any:
    return true;
  }

  return false;
}

std::expected<schema, diagnostics> parse_schema_tokens(const source_map &map,
                                                             file_id id) {
  const auto &file = map.get(id);
  auto tokens = lexer(file.text(), id).lex();
  if (!tokens)
    return std::unexpected(diagnostics{std::move(tokens.error())});

  auto doc = detail::parse_schema_value(*tokens);
  if (!doc)
    return std::unexpected(diagnostics{std::move(doc.error())});

  return finish_schema(std::move(*doc), {});
}

std::expected<schema, diagnostics>
parse_schema(source_map &map, std::string name, std::string text) {
  auto id = map.add(name, std::move(text));
  if (!id)
    return std::unexpected(diagnostics{make_io_error(name, id.error())});

  return parse_schema_tokens(map, *id);
}

std::expected<schema, diagnostics>
load_schema(source_map &map, const file_path &path) {
  if (path.extension() != ".orchard")
    return std::unexpected(
        diagnostics{make_io_error(path, io_error::not_orchard_file)});

  auto id = map.add_file(path);
  if (!id)
    return std::unexpected(diagnostics{make_io_error(path, id.error())});

  return parse_schema_tokens(map, *id);
}

namespace detail {

std::expected<schema, diagnostics> build_schema_from_value(value doc) {
  return finish_schema(std::move(doc), {});
}

} // namespace detail

} // namespace orchard::dot
