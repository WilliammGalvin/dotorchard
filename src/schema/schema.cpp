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
#include "timestamp.hpp"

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

// One edge of the active import chain, for cycle reports.
struct import_edge {
  std::string path; // normalized absolute path of the imported file
  source_span use_span; // statement that pulled it in (`no_span` at the root)
};

bool has_marker(const table &definition, std::string_view marker) {
  const auto *flag_value = definition.get(marker);
  const auto *flag = flag_value != nullptr ? flag_value->as_bool() : nullptr;
  return flag != nullptr && *flag;
}

bool is_public_field(const table &definition) {
  return has_marker(definition, "pub");
}

bool is_alias_definition(const table &definition) {
  return has_marker(definition, detail::schema_alias_marker);
}

bool is_enum_definition(const table &definition) {
  return has_marker(definition, detail::schema_enum_marker);
}

bool is_declaration_definition(const table &definition) {
  return is_alias_definition(definition) || is_enum_definition(definition);
}

const table *definition_named(const table &root, std::string_view name) {
  const value *found = root.get(name);
  return found != nullptr ? found->as_table() : nullptr;
}

void strip_pub_markers(table &fields) {
  for (auto &entry : fields) {
    if (auto *definition = entry.val.as_table())
      definition->erase("pub");
  }
}

source_span key_span_of(const table &fields, std::string_view name) {
  for (const auto &entry : fields) {
    if (entry.key == name)
      return span_of(entry);
  }
  return no_span;
}

void copy_entry(table &out, const entry &member) {
  entry slot;
  slot.key = member.key;
  slot.key_span = member.key_span;
  slot.val = member.val;
  (void)out.insert(std::move(slot));
}

// Expands `@type` aliases and `@enum` declarations in a merged schema
// table. Declarations stay in the table when `strip_declarations` is false
// (an imported file must still expose its public aliases/enums to the
// importer); the final top-level schema removes them.
bool expand_schema_declarations(table &root, diagnostics &errors,
                                bool strip_declarations);

// Copies every constraint entry of a declaration except the internal
// markers and the `pub` visibility flag.
table copy_constraints(const table &definition) {
  table out;
  for (const auto &member : definition) {
    if (member.key == "pub" ||
        member.key == detail::schema_alias_marker ||
        member.key == detail::schema_enum_marker)
      continue;
    copy_entry(out, member);
  }

  return out;
}

// Overlays `definition`'s constraints on `base` (the use site wins per
// key). `type` is handled separately by the caller because it names the
// alias rather than a concrete type. A `fields` table replaces wholesale.
void overlay_constraints(table &base, const table &definition) {
  for (const auto &member : definition) {
    if (member.key == "type" || member.key == "pub" ||
        member.key == detail::schema_alias_marker ||
        member.key == detail::schema_enum_marker)
      continue;

    base.set(member.key, member.val);
  }
}

struct alias_resolver {
  const table &root;
  diagnostics &errors;
  std::vector<std::string> active;
  std::vector<std::pair<std::string, table>> resolved;
  std::vector<std::string> failed;

  // Returns the concrete definition for alias `name`, or nullopt after
  // reporting an unknown base type or a cycle.
  std::optional<table> resolve(std::string_view name);

  void mark_failed(std::string_view name) {
    for (const auto &failed_name : failed) {
      if (failed_name == name)
        return;
    }

    failed.emplace_back(name);
  }
};

bool expand_field_table(table &fields, alias_resolver &resolver);

std::optional<table> alias_resolver::resolve(std::string_view name) {
  for (const auto &cached : resolved) {
    if (cached.first == name)
      return cached.second;
  }

  for (const auto &failed_name : failed) {
    if (failed_name == name)
      return std::nullopt;
  }

  const table *definition = definition_named(root, name);
  if (definition == nullptr || !is_alias_definition(*definition))
    return std::nullopt;

  auto cycle = active.end();
  for (auto it = active.begin(); it != active.end(); ++it) {
    if (*it == name) {
      cycle = it;
      break;
    }
  }

  if (cycle != active.end()) {
    std::string chain;
    for (auto it = cycle; it != active.end(); ++it) {
      chain += "'" + *it + "' -> ";
      mark_failed(*it);
    }
    chain += "'" + std::string(name) + "'";
    mark_failed(name);
    errors.push_back(make_error(diag_code::invalid_schema,
                                key_span_of(root, name),
                                "alias cycle " + chain));
    return std::nullopt;
  }

  const value *type_value = definition->get("type");
  const auto *type_text =
      type_value != nullptr ? type_value->as_string() : nullptr;
  if (type_text == nullptr)
    return std::nullopt;

  active.emplace_back(name);
  table result;
  bool ok = false;

  if (parse_schema_type(*type_text)) {
    result = copy_constraints(*definition);
    ok = true;
  } else {
    const table *base = definition_named(root, *type_text);
    if (base != nullptr && is_alias_definition(*base)) {
      auto base_definition = resolve(*type_text);
      if (base_definition) {
        result = std::move(*base_definition);
        overlay_constraints(result, *definition);
        ok = true;
      }
    } else if (base != nullptr && is_enum_definition(*base)) {
      mark_failed(name);
      errors.push_back(make_error(
          diag_code::invalid_schema, type_value->span(),
          "alias '" + std::string(name) + "' has unknown type '" +
              *type_text +
              "'; an alias takes a builtin type or another alias"));
    } else {
      mark_failed(name);
      errors.push_back(make_error(
          diag_code::invalid_schema, type_value->span(),
          "alias '" + std::string(name) + "' has unknown type '" +
              *type_text + "'"));
    }
  }

  if (ok) {
    if (value *fields_value = result.get("fields"); fields_value != nullptr) {
      if (auto *nested = fields_value->as_table())
        ok = expand_field_table(*nested, *this);
    }
  }

  active.pop_back();
  if (!ok) {
    mark_failed(name);
    return std::nullopt;
  }

  resolved.emplace_back(std::string(name), result);
  return result;
}

bool expand_field_definition(std::string_view name, table &definition,
                             alias_resolver &resolver) {
  const value *type_value = definition.get("type");
  if (type_value == nullptr)
    return true;

  const auto *type_text = type_value->as_string();
  if (type_text == nullptr)
    return true;

  const std::string type_name = *type_text;
  const source_span type_span = type_value->span();

  if (const table *enum_definition = definition_named(resolver.root, type_name);
      enum_definition != nullptr && is_enum_definition(*enum_definition)) {
    if (const value *one_of = definition.get("one_of"); one_of != nullptr) {
      resolver.errors.push_back(make_error(
          diag_code::invalid_schema, one_of->span(),
          field_label(name) + " cannot combine enum type '" + type_name +
              "' with an explicit 'one_of'"));
      return false;
    }

    // Enums desugar to `string` + `one_of`, so validation, defaults, codegen,
    // and model conversion all take the existing string path.
    definition.set("type", value(std::string("string")).with_span(type_span));
    if (const value *members = enum_definition->get("one_of"))
      definition.set("one_of", *members);
    return true;
  }

  if (const table *alias_definition = definition_named(resolver.root, type_name);
      alias_definition != nullptr && is_alias_definition(*alias_definition)) {
    auto alias = resolver.resolve(type_name);
    if (!alias)
      return false;

    // The field's own definition wins per key; the alias fills the rest.
    for (const auto &member : *alias) {
      if (member.key == "pub" ||
          member.key == detail::schema_alias_marker ||
          member.key == detail::schema_enum_marker)
        continue;

      if (member.key == "type") {
        definition.set("type", member.val);
        continue;
      }

      if (definition.get(member.key) == nullptr)
        definition.set(member.key, member.val);
    }
  }

  // Nested declarations may use aliases too, whether they came from the
  // field itself or from the alias definition.
  if (value *fields_value = definition.get("fields"); fields_value != nullptr) {
    if (auto *nested = fields_value->as_table())
      return expand_field_table(*nested, resolver);
  }

  return true;
}

bool expand_field_table(table &fields, alias_resolver &resolver) {
  bool ok = true;
  for (auto &member : fields) {
    auto *definition = member.val.as_table();
    if (definition == nullptr || is_declaration_definition(*definition))
      continue;

    if (!expand_field_definition(member.key, *definition, resolver))
      ok = false;
  }

  return ok;
}

bool expand_schema_declarations(table &root, diagnostics &errors,
                                bool strip_declarations) {
  alias_resolver resolver{root, errors, {}, {}, {}};
  bool ok = true;

  // Resolve every alias up front so unknown bases and cycles are reported
  // even when the alias is never used.
  for (const auto &member : root) {
    const auto *definition = member.val.as_table();
    if (definition != nullptr && is_alias_definition(*definition)) {
      if (!resolver.resolve(member.key))
        ok = false;
    }
  }

  for (auto &member : root) {
    auto *definition = member.val.as_table();
    if (definition == nullptr || is_declaration_definition(*definition))
      continue;

    if (!expand_field_definition(member.key, *definition, resolver))
      ok = false;
  }

  if (strip_declarations) {
    std::vector<std::string> declarations;
    for (const auto &member : root) {
      const auto *definition = member.val.as_table();
      if (definition != nullptr && is_declaration_definition(*definition))
        declarations.push_back(member.key);
    }

    for (const auto &name : declarations)
      root.erase(name);
  }

  return ok;
}

// Merges one import's declarations into `fields`. Full imports take every
// public top-level field; selective imports take exactly the named fields,
// aliases, and enums, which must exist and be public.
std::expected<void, diagnostics>
merge_import(table &fields, const table &target,
             const detail::schema_import &import) {
  const auto provide = [&](const entry &member) -> std::expected<void, diagnostics> {
    if (fields.get(member.key) != nullptr) {
      auto error = make_error(
          diag_code::invalid_schema, import.span,
          "import of '" + import.path + "' provides '" + member.key +
              "', which is already declared");
      error = std::move(error).with_note(key_span_of(fields, member.key),
                                         "already declared here");
      return std::unexpected(diagnostics{std::move(error)});
    }
    copy_entry(fields, member);
    return {};
  };

  if (import.names.empty()) {
    for (const auto &entry : target) {
      const auto *definition = entry.val.as_table();
      if (definition == nullptr || !is_public_field(*definition))
        continue;
      if (auto res = provide(entry); !res)
        return res;
    }
    return {};
  }

  for (std::size_t i = 0; i < import.names.size(); ++i) {
    const std::string &name = import.names[i];
    const source_span name_span = import.name_spans[i];
    const value *found = target.get(name);
    const auto *definition =
        found != nullptr ? found->as_table() : nullptr;
    if (definition == nullptr) {
      return std::unexpected(diagnostics{make_error(
          diag_code::invalid_schema, name_span,
          "import of '" + import.path + "' has no field, alias, or enum '" +
              name + "'")});
    }
    if (!is_public_field(*definition)) {
      return std::unexpected(diagnostics{make_error(
          diag_code::invalid_schema, name_span,
          "field, alias, or enum '" + name + "' is private in '" +
              import.path + "'; mark it 'pub' to import it")});
    }
    for (const auto &entry : target) {
      if (entry.key == name) {
        if (auto res = provide(entry); !res)
          return res;
        break;
      }
    }
  }
  return {};
}

// Recursively resolves `imports` into `fields`. `active` holds the chain of
// files currently being resolved, so cycles fail with `import_cycle`
// instead of recursing forever.
std::expected<void, diagnostics> resolve_schema_imports(
    source_map &map, table &fields,
    const std::vector<detail::schema_import> &imports, const file_path &base,
    std::vector<import_edge> &active) {
  for (const auto &import : imports) {
    file_path target = import.path;
    if (!target.is_absolute())
      target = base / target;
    const std::string normal =
        std::filesystem::absolute(target).lexically_normal().string();

    const auto cycle = std::ranges::find_if(
        active, [&](const import_edge &edge) { return edge.path == normal; });
    if (cycle != active.end()) {
      auto error = make_error(diag_code::import_cycle, import.span,
                              "cyclic schema import of '" + import.path + "'");
      for (const auto &edge : active)
        error = std::move(error).with_note(edge.use_span, "imported here");
      return std::unexpected(diagnostics{std::move(error)});
    }

    if (!is_orchard_path(target)) {
      auto error = make_io_error(target, io_error::not_orchard_file);
      error = std::move(error).with_note(import.path_span, "imported here");
      return std::unexpected(diagnostics{std::move(error)});
    }

    auto id = map.add_file(target);
    if (!id) {
      auto error = make_io_error(target, id.error());
      error = std::move(error).with_note(import.path_span, "imported here");
      return std::unexpected(diagnostics{std::move(error)});
    }

    const auto &file = map.get(*id);
    auto tokens = lexer(file.text(), *id).lex();
    if (!tokens) {
      auto error = std::move(tokens.error())
                       .with_note(import.path_span, "imported here");
      return std::unexpected(diagnostics{std::move(error)});
    }

    auto parsed = detail::parse_schema_value(*tokens);
    if (!parsed) {
      auto error = std::move(parsed.error())
                       .with_note(import.path_span, "imported here");
      return std::unexpected(diagnostics{std::move(error)});
    }

    auto *target_fields = parsed->root.as_table();
    if (target_fields == nullptr) {
      auto error =
          make_error(diag_code::invalid_schema, parsed->root.span(),
                     "schema root must be a table")
              .with_note(import.path_span, "imported here");
      return std::unexpected(diagnostics{std::move(error)});
    }

    active.push_back({normal, import.span});
    auto resolved = resolve_schema_imports(map, *target_fields,
                                           parsed->imports,
                                           target.parent_path(), active);
    active.pop_back();
    if (!resolved)
      return std::unexpected(std::move(resolved.error()));

    // Expand this file's own aliases/enums before exporting declarations, so
    // a public field that uses a private alias travels fully resolved. Keep
    // the declaration entries themselves for the importer.
    diagnostics expand_errors;
    if (!expand_schema_declarations(*target_fields, expand_errors, false)) {
      for (auto &error : expand_errors)
        error = std::move(error).with_note(import.path_span, "imported here");
      return std::unexpected(std::move(expand_errors));
    }

    if (auto merged = merge_import(fields, *target_fields, import); !merged)
      return std::unexpected(std::move(merged.error()));
  }

  return {};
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

  if (field.type == schema_type::string ||
      field.type == schema_type::timestamp) {
    const auto length = static_cast<std::int64_t>(v.as_string()->size());

    if (field.min_length && length < *field.min_length)
      return "is shorter than minimum length " +
             std::to_string(*field.min_length);

    if (field.max_length && length > *field.max_length)
      return "is longer than maximum length " +
             std::to_string(*field.max_length);

    if (field.type == schema_type::timestamp &&
        !detail::is_valid_timestamp(*v.as_string()))
      return "is not a valid RFC 3339 timestamp";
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
      field.type != schema_type::string &&
      field.type != schema_type::timestamp) {
    invalid(errors, span,
            field_label(field.name) +
                " 'min_length' and 'max_length' are only valid for strings "
                "and timestamps");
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
        // `of` accepts builtin type names only. Aliases and enums are
        // deliberately expanded at the field's own type, not inside list
        // element strings; a custom name here is the same error as any
        // other unknown list type. Use a nested `fields` block for table
        // elements, or a top-level field whose `type` is the alias.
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
  } else if (field.type == schema_type::table && !field.allow_unknown) {
    invalid(errors, span,
            field_label(field.name) + " table fields require nested fields "
                                      "or 'allow_unknown'");
  } else if (field.type == schema_type::list &&
             field.element_type == schema_type::table &&
             !field.allow_unknown) {
    invalid(errors, span,
            field_label(field.name) +
                " lists of tables require nested fields or 'allow_unknown'");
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

  // Flat shape: every top-level member is a field definition except the
  // file-level `allow_unknown` flag. (The `fields` wrapper was removed in
  // 2.0.0.)
  bool allow_unknown = false;
  table definitions;
  for (const auto &member : *root) {
    if (member.key == "allow_unknown") {
      const auto *flag = member.val.as_bool();
      if (!flag) {
        invalid(errors, member.val.span(),
                "schema 'allow_unknown' must be a bool");
      } else {
        allow_unknown = *flag;
      }
      continue;
    }

    // Duplicates are already rejected by the parser; the copy preserves
    // key spans for downstream diagnostics.
    copy_entry(definitions, member);
  }

  return schema(build_fields(definitions, errors, 0), allow_unknown,
                v.span());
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
  case schema_type::timestamp:
    return "timestamp";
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

  if (name == "timestamp")
    return schema_type::timestamp;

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
  case schema_type::timestamp:
    return value == value_type::string;
  case schema_type::any:
    return true;
  }

  return false;
}

std::expected<schema, diagnostics> parse_schema_tokens(source_map &map,
                                                             file_id id) {
  const auto &file = map.get(id);
  auto tokens = lexer(file.text(), id).lex();
  if (!tokens)
    return std::unexpected(diagnostics{std::move(tokens.error())});

  auto parsed = detail::parse_schema_value(*tokens);
  if (!parsed)
    return std::unexpected(diagnostics{std::move(parsed.error())});

  auto *fields = parsed->root.as_table();
  if (fields == nullptr) {
    return std::unexpected(diagnostics{make_error(
        diag_code::invalid_schema, parsed->root.span(),
        "schema root must be a table")});
  }

  // Seed the chain with this file so self-imports report a cycle.
  const std::string self = std::filesystem::absolute(file_path(file.name()))
                               .lexically_normal()
                               .string();
  std::vector<import_edge> active{{self, no_span}};
  if (auto resolved = resolve_schema_imports(
          map, *fields, parsed->imports,
          file_path(file.name()).parent_path(), active);
      !resolved)
    return std::unexpected(std::move(resolved.error()));

  strip_pub_markers(*fields);

  diagnostics expand_errors;
  if (!expand_schema_declarations(*fields, expand_errors, true))
    return std::unexpected(std::move(expand_errors));

  return finish_schema(parsed->root, {});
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
  if (!is_orchard_path(path))
    return std::unexpected(
        diagnostics{make_io_error(path, io_error::not_orchard_file)});

  auto id = map.add_file(path);
  if (!id)
    return std::unexpected(diagnostics{make_io_error(path, id.error())});

  return parse_schema_tokens(map, *id);
}

} // namespace orchard::dot
