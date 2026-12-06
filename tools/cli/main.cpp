// orchard CLI, built on petal: the interface is declared in
// orchard.cli.orchard and generated at build time; the handlers below
// implement it with orchard::dot (plus orchard_codegen for `gen`).

#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <orchard/dot.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "generator.hpp"
#include "orchard.cli.hpp"

namespace orchard_cli {

namespace {

bool is_schema_path(const orchard::dot::file_path &path) {
  const std::string name = path.filename().string();
  constexpr std::string_view suffix = ".schema.orchard";
  return name.size() > suffix.size() && name.ends_with(suffix);
}

std::string read_stdin() {
  return std::string(std::istreambuf_iterator<char>(std::cin),
                     std::istreambuf_iterator<char>());
}

} // namespace

int cmd_validate(const petal::command_context &ctx) {
  const auto positionals = ctx.positionals();
  if (positionals.empty())
    return petal::exit_usage;

  const std::string input{positionals[0]};

  orchard::dot::source_map map;
  if (input == "-") {
    // String loads resolve `@schema` against the working directory and
    // have no sibling default; custom tags fail closed without a host
    // resolver, which this CLI does not supply.
    auto doc = orchard::dot::load(map, "<stdin>", read_stdin());
    if (!doc) {
      std::cerr << orchard::dot::render_all(doc.error(), map);
      return 1;
    }
    if (!doc->warnings.empty())
      std::cerr << orchard::dot::render_all(doc->warnings, map);
    return 0;
  }

  const orchard::dot::file_path path = input;
  if (is_schema_path(path)) {
    auto schema = orchard::dot::load_schema(map, path);
    if (!schema) {
      std::cerr << orchard::dot::render_all(schema.error(), map);
      return 1;
    }
    return 0;
  }

  auto doc = orchard::dot::load(map, path);
  if (!doc) {
    std::cerr << orchard::dot::render_all(doc.error(), map);
    return 1;
  }
  if (!doc->warnings.empty())
    std::cerr << orchard::dot::render_all(doc->warnings, map);
  return 0;
}

int cmd_gen(const petal::command_context &ctx) {
  const auto positionals = ctx.positionals();
  if (positionals.empty())
    return petal::exit_usage;

  const std::filesystem::path schema_path{std::string(positionals[0])};

  std::string root_name;
  if (const auto name = ctx.value("name"); name.has_value())
    root_name = std::string(*name);

  std::string namespace_name;
  if (const auto space = ctx.value("namespace"); space.has_value())
    namespace_name = std::string(*space);

  std::optional<std::filesystem::path> output_path;
  if (const auto out = ctx.value("output"); out.has_value())
    output_path = std::string(*out);

  orchard::dot::source_map map;
  auto schema = orchard::dot::load_schema(map, schema_path);
  if (!schema) {
    std::cerr << orchard::dot::render_all(schema.error(), map);
    return 1;
  }

  if (root_name.empty())
    root_name =
        orchard::dot::codegen::default_root_name(schema_path.stem().string());

  const auto header = orchard::dot::codegen::generate_header(
      *schema, {.root_name = root_name, .namespace_name = namespace_name});

  if (!output_path) {
    std::cout << header;
    return 0;
  }

  std::ofstream out(*output_path, std::ios::binary);
  if (!out) {
    std::cerr << "cannot open output file: " << output_path->string() << '\n';
    return 1;
  }

  out << header;
  if (!out) {
    std::cerr << "failed to write output file: " << output_path->string()
              << '\n';
    return 1;
  }

  return 0;
}

} // namespace orchard_cli

int main(int argc, char **argv) { return orchard_cli::run(argc, argv); }
