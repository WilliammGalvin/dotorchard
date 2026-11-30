#include "generator.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <orchard/dot.hpp>
#include <string>

namespace {

int usage() {
  std::cerr
      << "usage: orchard-dot-gen <schema.orchard> [options]\n"
      << "\n"
      << "options:\n"
      << "  --name <root>       root struct name (default: schema file stem)\n"
      << "  --namespace <ns>    generated namespace (default: none)\n"
      << "  -o, --output <file> write header to a file (default: stdout)\n"
      << "  -h, --help          show this help\n";
  return 2;
}

} // namespace

int main(int argc, char **argv) {
  std::filesystem::path schema_path;
  std::string root_name;
  std::string namespace_name;
  std::optional<std::filesystem::path> output_path;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];

    if (arg == "-h" || arg == "--help") {
      usage();
      return 0;
    }

    if (arg == "--name") {
      if (i + 1 >= argc)
        return usage();
      root_name = argv[++i];
      continue;
    }

    if (arg == "--namespace") {
      if (i + 1 >= argc)
        return usage();
      namespace_name = argv[++i];
      continue;
    }

    if (arg == "-o" || arg == "--output") {
      if (i + 1 >= argc)
        return usage();
      output_path = argv[++i];
      continue;
    }

    if (!schema_path.empty())
      return usage();

    schema_path = arg;
  }

  if (schema_path.empty())
    return usage();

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
