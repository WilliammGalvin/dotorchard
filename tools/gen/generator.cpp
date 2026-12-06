#include "generator.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace orchard::dot::codegen {

namespace {

constexpr std::string_view cpp_keywords[] = {
    "alignas",       "alignof",      "and",          "and_eq",
    "asm",           "atomic_cancel", "atomic_commit", "atomic_noexcept",
    "auto",          "bitand",       "bitor",        "bool",
    "break",         "case",         "catch",        "char",
    "char8_t",       "char16_t",     "char32_t",     "class",
    "compl",         "concept",      "const",        "consteval",
    "constexpr",     "constinit",    "const_cast",   "continue",
    "co_await",      "co_return",    "co_yield",     "decltype",
    "default",       "delete",       "do",           "double",
    "dynamic_cast",  "else",         "enum",         "explicit",
    "export",        "extern",       "false",        "float",
    "for",           "friend",       "goto",         "if",
    "import",        "inline",       "int",          "long",
    "module",        "mutable",      "namespace",    "new",
    "noexcept",      "not",          "not_eq",       "nullptr",
    "operator",      "or",           "or_eq",        "private",
    "protected",     "public",       "reflexpr",     "register",
    "reinterpret_cast", "requires",  "return",       "short",
    "signed",        "sizeof",       "static",       "static_assert",
    "static_cast",   "struct",       "switch",       "synchronized",
    "template",      "this",         "thread_local", "throw",
    "true",          "try",          "typedef",      "typeid",
    "typename",      "union",        "unsigned",     "using",
    "virtual",       "void",         "volatile",     "wchar_t",
    "while",         "xor",          "xor_eq",
};

bool is_keyword(std::string_view name) {
  for (const auto keyword : cpp_keywords) {
    if (keyword == name)
      return true;
  }

  return false;
}

std::string sanitize(std::string_view name) {
  std::string out;
  out.reserve(name.size() + 1);

  for (const char c : name) {
    const auto ch = static_cast<unsigned char>(c);
    if (std::isalnum(ch) || c == '_')
      out += c;
    else
      out += '_';
  }

  if (out.empty())
    out = "value";

  if (std::isdigit(static_cast<unsigned char>(out.front())))
    out.insert(out.begin(), '_');

  if (is_keyword(out))
    out += '_';

  return out;
}

std::string sanitize_namespace(std::string_view name) {
  if (name.empty())
    return {};

  std::string out;
  std::size_t begin = 0;

  while (begin <= name.size()) {
    const auto end = name.find("::", begin);
    const auto part = name.substr(
        begin, end == std::string_view::npos ? name.size() - begin
                                             : end - begin);

    if (!out.empty())
      out += "::";

    out += sanitize(part);

    if (end == std::string_view::npos)
      break;

    begin = end + 2;
  }

  return out;
}

std::string scalar_type(schema_type type) {
  switch (type) {
  case schema_type::string:
  case schema_type::timestamp:
    return "std::string";
  case schema_type::integer:
    return "std::int64_t";
  case schema_type::floating:
  case schema_type::number:
    return "double";
  case schema_type::boolean:
    return "bool";
  case schema_type::any:
  case schema_type::list:
  case schema_type::table:
    break;
  }

  return "::orchard::dot::value";
}

bool is_table_field(const field_schema &field) {
  return field.type == schema_type::table ||
         (field.type == schema_type::list &&
          field.element_type == schema_type::table);
}

std::string child_name(std::string_view parent, std::string_view field) {
  return std::string(parent) + "_" + sanitize(field);
}

std::string cpp_type(const field_schema &field, const std::string &child) {
  if (field.type == schema_type::table)
    return child;

  if (field.type != schema_type::list)
    return scalar_type(field.type);

  if (!field.element_type)
    return "std::vector<::orchard::dot::value>";

  if (*field.element_type == schema_type::table)
    return "std::vector<" + child + ">";

  if (*field.element_type == schema_type::list)
    return "std::vector<std::vector<::orchard::dot::value>>";

  return "std::vector<" + scalar_type(*field.element_type) + ">";
}

std::vector<std::string>
unique_member_names(const std::vector<field_schema> &fields) {
  std::vector<std::string> names;
  names.reserve(fields.size());

  for (const auto &field : fields) {
    const auto base = sanitize(field.name);
    std::string name = base;
    int suffix = 2;

    while (std::ranges::find(names, name) != names.end())
      name = base + "_" + std::to_string(suffix++);

    names.push_back(std::move(name));
  }

  return names;
}

std::vector<std::string>
unique_child_names(const std::vector<field_schema> &fields,
                   const std::string &struct_name) {
  std::vector<std::string> names(fields.size());
  std::vector<std::string> used;

  for (std::size_t i = 0; i < fields.size(); ++i) {
    if (!is_table_field(fields[i]))
      continue;

    const auto base = child_name(struct_name, fields[i].name);
    std::string name = base;
    int suffix = 2;

    while (std::ranges::find(used, name) != used.end())
      name = base + "_" + std::to_string(suffix++);

    used.push_back(name);
    names[i] = std::move(name);
  }

  return names;
}

void emit_table(std::ostream &out, const std::vector<field_schema> &fields,
                const std::string &struct_name, bool allow_unknown) {
  const auto children = unique_child_names(fields, struct_name);

  for (std::size_t i = 0; i < fields.size(); ++i) {
    if (!children[i].empty()) {
      emit_table(out, fields[i].fields, children[i], fields[i].allow_unknown);
    }
  }

  const auto members = unique_member_names(fields);

  out << "struct " << struct_name << " {\n";
  for (std::size_t i = 0; i < fields.size(); ++i) {
    std::string type = cpp_type(fields[i], children[i]);
    if (!fields[i].required)
      type = "std::optional<" + type + ">";

    out << "  " << type << " " << members[i] << "{};\n";
  }
  out << "};\n\n";

  out << "inline ::orchard::dot::convert_result_all<" << struct_name << ">\n"
      << "from_value_all(::orchard::dot::tag<" << struct_name
      << ">, const ::orchard::dot::value &v) {\n"
      << "  ::orchard::dot::table_reader reader(v);\n";

  if (allow_unknown)
    out << "  reader.allow_unknown();\n";

  out << "  " << struct_name << " out;\n";
  for (std::size_t i = 0; i < fields.size(); ++i) {
    out << "  reader." << (fields[i].required ? "required" : "optional")
        << "(\"" << fields[i].name << "\", out." << members[i] << ");\n";
  }
  out << "  return reader.finish_all(std::move(out));\n";
  out << "}\n\n";

  out << "inline ::orchard::dot::convert_result<" << struct_name << ">\n"
      << "from_value(::orchard::dot::tag<" << struct_name
      << ">, const ::orchard::dot::value &v) {\n"
      << "  auto result = from_value_all(::orchard::dot::tag<" << struct_name
      << ">{}, v);\n"
      << "  if (!result)\n"
      << "    return std::unexpected(std::move(result.error().front()));\n"
      << "  return std::move(*result);\n"
      << "}\n\n";
}

} // namespace

std::string default_root_name(const std::string &file_stem) {
  std::string_view stem = file_stem;

  if (stem.ends_with(".schema"))
    stem.remove_suffix(7);

  return sanitize(stem);
}

std::string generate_header(const schema &s, const options &opts) {
  const std::string root =
      sanitize(opts.root_name.empty() ? "generated_root" : opts.root_name);
  const std::string ns = sanitize_namespace(opts.namespace_name);

  std::ostringstream out;
  out << "// Generated by orchard-dot-gen. Do not edit.\n"
      << "#pragma once\n\n"
      << "#include <cstdint>\n"
      << "#include <expected>\n"
      << "#include <optional>\n"
      << "#include <string>\n"
      << "#include <utility>\n"
      << "#include <vector>\n"
      << "#include <orchard/dot.hpp>\n\n";

  if (!ns.empty())
    out << "namespace " << ns << " {\n\n";

  emit_table(out, s.fields(), root, s.allow_unknown());

  if (!ns.empty())
    out << "} // namespace " << ns << "\n";

  return out.str();
}

} // namespace orchard::dot::codegen
