#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <orchard/dot/schema/validator.hpp>
#include <string>
#include <string_view>

#include "timestamp.hpp"

namespace orchard::dot {

namespace {

std::string path_join(std::string_view prefix, std::string_view name) {
  if (prefix.empty())
    return std::string(name);

  return std::string(prefix) + "." + std::string(name);
}

std::string display_path(std::string_view path) {
  if (path.empty())
    return "document";

  return "'" + std::string(path) + "'";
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

void validate_number_range(const value &v, const field_schema &field,
                           std::string_view path, diagnostics &out) {
  if (const auto *number = v.as_int()) {
    if (field.min) {
      if (const auto *min = field.min->as_int()) {
        if (*number < *min) {
          out.push_back(make_error(
              diag_code::out_of_range, v.span(),
              display_path(path) + " is below minimum " +
                  std::to_string(*min)));
        }
      } else if (const auto *min = field.min->as_float()) {
        if (static_cast<double>(*number) < *min) {
          out.push_back(make_error(
              diag_code::out_of_range, v.span(),
              display_path(path) + " is below minimum " +
                  std::to_string(*min)));
        }
      }
    }

    if (field.max) {
      if (const auto *max = field.max->as_int()) {
        if (*number > *max) {
          out.push_back(make_error(
              diag_code::out_of_range, v.span(),
              display_path(path) + " is above maximum " +
                  std::to_string(*max)));
        }
      } else if (const auto *max = field.max->as_float()) {
        if (static_cast<double>(*number) > *max) {
          out.push_back(make_error(
              diag_code::out_of_range, v.span(),
              display_path(path) + " is above maximum " +
                  std::to_string(*max)));
        }
      }
    }

    return;
  }

  if (const auto *number = v.as_float()) {
    double min = 0.0;
    double max = 0.0;
    bool has_min = false;
    bool has_max = false;

    if (field.min) {
      if (const auto *min_int = field.min->as_int()) {
        min = static_cast<double>(*min_int);
        has_min = true;
      } else if (const auto *min_float = field.min->as_float()) {
        min = *min_float;
        has_min = true;
      }
    }

    if (field.max) {
      if (const auto *max_int = field.max->as_int()) {
        max = static_cast<double>(*max_int);
        has_max = true;
      } else if (const auto *max_float = field.max->as_float()) {
        max = *max_float;
        has_max = true;
      }
    }

    if (has_min && *number < min) {
      out.push_back(make_error(
          diag_code::out_of_range, v.span(),
          display_path(path) + " is below minimum " + std::to_string(min)));
    }

    if (has_max && *number > max) {
      out.push_back(make_error(
          diag_code::out_of_range, v.span(),
          display_path(path) + " is above maximum " + std::to_string(max)));
    }
  }
}

void add_type_mismatch(diagnostics &out, const value &v,
                       schema_type expected, std::string_view path) {
  out.push_back(make_error(
      diag_code::type_mismatch, v.span(),
      display_path(path) + ": expected " +
          std::string(schema_type_name(expected)) + ", found " +
          std::string(type_name(v.kind()))));
}

void validate_fields(const table &tbl, const std::vector<field_schema> &fields,
                     bool allow_unknown, source_span table_span,
                     std::string_view prefix, diagnostics &out);

void validate_scalar(const value &v, const field_schema &field,
                     std::string_view path, diagnostics &out) {
  if (!field.one_of.empty() &&
      !std::ranges::any_of(field.one_of,
                           [&](const value &allowed) { return allowed == v; })) {
    out.push_back(make_error(
        diag_code::not_one_of, v.span(),
        display_path(path) + " is not one of the allowed values"));
  }

  if (field.type == schema_type::number) {
    validate_number_range(v, field, path, out);
    return;
  }

  if (field.type == schema_type::string) {
    const auto length = static_cast<std::int64_t>(v.as_string()->size());

    if (field.min_length && length < *field.min_length) {
      out.push_back(make_error(
          diag_code::out_of_range, v.span(),
          display_path(path) + " is shorter than minimum length " +
              std::to_string(*field.min_length)));
    }

    if (field.max_length && length > *field.max_length) {
      out.push_back(make_error(
          diag_code::out_of_range, v.span(),
          display_path(path) + " is longer than maximum length " +
              std::to_string(*field.max_length)));
    }
  }

  if (field.type == schema_type::timestamp) {
    const auto length = static_cast<std::int64_t>(v.as_string()->size());

    if (field.min_length && length < *field.min_length) {
      out.push_back(make_error(
          diag_code::out_of_range, v.span(),
          display_path(path) + " is shorter than minimum length " +
              std::to_string(*field.min_length)));
    }

    if (field.max_length && length > *field.max_length) {
      out.push_back(make_error(
          diag_code::out_of_range, v.span(),
          display_path(path) + " is longer than maximum length " +
              std::to_string(*field.max_length)));
    }

    if (!detail::is_valid_timestamp(*v.as_string())) {
      out.push_back(make_error(diag_code::invalid_timestamp, v.span(),
                               display_path(path) +
                                   " is not a valid RFC 3339 timestamp"));
    }
  }

  if (field.type == schema_type::integer) {
    const auto number = *v.as_int();

    if (field.min) {
      if (const auto *min = field.min->as_int(); min && number < *min) {
        out.push_back(make_error(
            diag_code::out_of_range, v.span(),
            display_path(path) + " is below minimum " +
                std::to_string(*min)));
      }
    }

    if (field.max) {
      if (const auto *max = field.max->as_int(); max && number > *max) {
        out.push_back(make_error(
            diag_code::out_of_range, v.span(),
            display_path(path) + " is above maximum " +
                std::to_string(*max)));
      }
    }
  }

  if (field.type == schema_type::floating) {
    const auto number = *v.as_float();
    double bound = 0.0;

    if (field.min) {
      if (const auto *min = field.min->as_float()) {
        bound = *min;
      } else if (const auto *min_int = field.min->as_int()) {
        bound = static_cast<double>(*min_int);
      } else {
        return;
      }

      if (number < bound) {
        out.push_back(make_error(
            diag_code::out_of_range, v.span(),
            display_path(path) + " is below minimum " +
                std::to_string(bound)));
      }
    }

    if (field.max) {
      if (const auto *max = field.max->as_float()) {
        bound = *max;
      } else if (const auto *max_int = field.max->as_int()) {
        bound = static_cast<double>(*max_int);
      } else {
        return;
      }

      if (number > bound) {
        out.push_back(make_error(
            diag_code::out_of_range, v.span(),
            display_path(path) + " is above maximum " +
                std::to_string(bound)));
      }
    }
  }
}

void validate_value(const value &v, const field_schema &field,
                    std::string_view path, diagnostics &out) {
  if (!matches(field.type, v.kind())) {
    add_type_mismatch(out, v, field.type, path);
    return;
  }

  if (field.type == schema_type::list) {
    const auto *items = v.as_list();
    const auto count = static_cast<std::int64_t>(items->size());

    if (field.min_items && count < *field.min_items) {
      out.push_back(make_error(
          diag_code::out_of_range, v.span(),
          display_path(path) + " has fewer than minimum items " +
              std::to_string(*field.min_items)));
    }

    if (field.max_items && count > *field.max_items) {
      out.push_back(make_error(
          diag_code::out_of_range, v.span(),
          display_path(path) + " has more than maximum items " +
              std::to_string(*field.max_items)));
    }

    if (field.unique && has_duplicates(*items)) {
      out.push_back(make_error(diag_code::duplicate_item, v.span(),
                               display_path(path) +
                                   " contains duplicate items"));
    }

    if (field.element_type) {
      for (std::size_t i = 0; i < items->size(); ++i) {
        const auto &item = (*items)[i];
        const std::string item_path =
            std::string(path) + "[" + std::to_string(i) + "]";

        if (!matches(*field.element_type, item.kind())) {
          add_type_mismatch(out, item, *field.element_type, item_path);
          continue;
        }

        if (*field.element_type == schema_type::timestamp) {
          // List items skip length checks like other scalars, but a
          // mistyped timestamp is invalid data, not a violated constraint.
          const auto *text = item.as_string();
          if (text != nullptr && !detail::is_valid_timestamp(*text)) {
            out.push_back(make_error(
                diag_code::invalid_timestamp, item.span(),
                display_path(item_path) +
                    " is not a valid RFC 3339 timestamp"));
          }
        }

        if (*field.element_type == schema_type::table) {
          validate_fields(*item.as_table(), field.fields, field.allow_unknown,
                          item.span(), item_path, out);
        }
      }
    }

    return;
  }

  if (field.type == schema_type::table) {
    const auto *tbl = v.as_table();
    validate_fields(*tbl, field.fields, field.allow_unknown, v.span(), path,
                    out);
    return;
  }

  validate_scalar(v, field, path, out);
}

void validate_fields(const table &tbl, const std::vector<field_schema> &fields,
                     bool allow_unknown, source_span table_span,
                     std::string_view prefix, diagnostics &out) {
  for (const auto &field : fields) {
    const std::string path = path_join(prefix, field.name);
    const value *found = tbl.get(field.name);

    if (!found) {
      if (field.required && !field.default_value) {
        out.push_back(make_error(diag_code::missing_key, table_span,
                                 "missing required key '" + path + "'"));
      }

      continue;
    }

    validate_value(*found, field, path, out);
  }

  if (!allow_unknown) {
    for (const auto &entry : tbl) {
      if (find_field(fields, entry.key))
        continue;

      const source_span span =
          entry.key_span.has_file() ? entry.key_span : table_span;
      const std::string path = path_join(prefix, entry.key);
      out.push_back(make_error(diag_code::unknown_key, span,
                               "unknown key '" + path + "'"));
    }
  }
}

void apply_fields(table &tbl, const std::vector<field_schema> &fields);

void apply_nested(value &v, const field_schema &field) {
  if (field.type == schema_type::table) {
    if (auto *tbl = v.as_table())
      apply_fields(*tbl, field.fields);

    return;
  }

  if (field.type == schema_type::list &&
      field.element_type == schema_type::table) {
    if (auto *items = v.as_list()) {
      for (auto &item : *items) {
        if (auto *tbl = item.as_table())
          apply_fields(*tbl, field.fields);
      }
    }
  }
}

void apply_fields(table &tbl, const std::vector<field_schema> &fields) {
  for (const auto &field : fields) {
    if (auto *existing = tbl.find(field.name)) {
      apply_nested(existing->val, field);
      continue;
    }

    if (!field.default_value)
      continue;

    auto result =
        tbl.insert(entry{field.name, *field.default_value, field.span});
    if (result.inserted)
      apply_nested(result.where->val, field);
  }
}

} // namespace

void apply_defaults(value &doc, const schema &s) {
  if (auto *tbl = doc.as_table())
    apply_fields(*tbl, s.fields());
}

diagnostics validate(const value &doc, const schema &s) {
  diagnostics out;

  const auto *tbl = doc.as_table();
  if (!tbl) {
    add_type_mismatch(out, doc, schema_type::table, "");
    return out;
  }

  validate_fields(*tbl, s.fields(), s.allow_unknown(), doc.span(), "", out);
  return out;
}

} // namespace orchard::dot
