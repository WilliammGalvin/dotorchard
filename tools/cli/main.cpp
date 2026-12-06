#include "generator.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <orchard/dot.hpp>
#include <string>
#include <string_view>
#include <vector>

namespace {

void print_usage(std::ostream &out) {
  out << "usage: orchard <command> [options]\n"
      << "\n"
      << "commands:\n"
      << "  validate (<document.orchard> | <schema.orchard> | -)\n"
      << "      validate a document or schema (reads stdin with -)\n"
      << "  gen <schema.orchard> [--name ROOT] [--namespace NS]\n"
      << "      [-o/--output FILE]\n"
      << "      generate C++ structs from a schema (stdout by default)\n"
      << "  -h, --help  show this help\n";
}

void print_validate_usage(std::ostream &out) {
  out << "usage: orchard validate (<document.orchard> | <schema.orchard> | "
         "-)\n"
      << "\n"
      << "Files named *.schema.orchard are checked as schemas; anything else\n"
      << "is loaded as a document (schema from the directive or sibling).\n"
      << "- reads the document from standard input.\n";
}

void print_gen_usage(std::ostream &out) {
  out << "usage: orchard gen <schema.orchard> [options]\n"
      << "\n"
      << "options:\n"
      << "  --name <root>       root struct name (default: schema file stem)\n"
      << "  --namespace <ns>    generated namespace (default: none)\n"
      << "  -o, --output <file> write header to a file (default: stdout)\n"
      << "  -h, --help          show this help\n";
}

bool is_schema_path(const orchard::dot::file_path &path) {
  const std::string name = path.filename().string();
  constexpr std::string_view suffix = ".schema.orchard";
  return name.size() > suffix.size() && name.ends_with(suffix);
}

std::string read_stdin() {
  return std::string(std::istreambuf_iterator<char>(std::cin),
                     std::istreambuf_iterator<char>());
}

int run_validate(const std::vector<std::string> &args) {
  const char *path_arg = nullptr;

  for (const auto &arg : args) {
    if (arg == "-h" || arg == "--help") {
      print_validate_usage(std::cout);
      return 0;
    }

    if (!path_arg)
      path_arg = arg.c_str();
    else {
      print_validate_usage(std::cerr);
      return 2;
    }
  }

  if (!path_arg) {
    print_validate_usage(std::cerr);
    return 2;
  }

  orchard::dot::source_map map;
  if (std::string_view(path_arg) == "-") {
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

  const orchard::dot::file_path path = path_arg;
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

int run_gen(const std::vector<std::string> &args) {
  std::filesystem::path schema_path;
  std::string root_name;
  std::string namespace_name;
  std::optional<std::filesystem::path> output_path;

  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string &arg = args[i];

    if (arg == "-h" || arg == "--help") {
      print_gen_usage(std::cout);
      return 0;
    }

    if (arg == "--name") {
      if (i + 1 >= args.size()) {
        print_gen_usage(std::cerr);
        return 2;
      }
      root_name = args[++i];
      continue;
    }

    if (arg == "--namespace") {
      if (i + 1 >= args.size()) {
        print_gen_usage(std::cerr);
        return 2;
      }
      namespace_name = args[++i];
      continue;
    }

    if (arg == "-o" || arg == "--output") {
      if (i + 1 >= args.size()) {
        print_gen_usage(std::cerr);
        return 2;
      }
      output_path = args[++i];
      continue;
    }

    if (!schema_path.empty()) {
      print_gen_usage(std::cerr);
      return 2;
    }

    schema_path = arg;
  }

  if (schema_path.empty()) {
    print_gen_usage(std::cerr);
    return 2;
  }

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

} // namespace

int main(int argc, char **argv) {
  if (argc < 2) {
    print_usage(std::cerr);
    return 2;
  }

  const std::string command = argv[1];
  if (command == "-h" || command == "--help") {
    print_usage(std::cout);
    return 0;
  }

  std::vector<std::string> rest;
  for (int i = 2; i < argc; ++i)
    rest.emplace_back(argv[i]);

  if (command == "validate")
    return run_validate(rest);

  if (command == "gen")
    return run_gen(rest);

  print_usage(std::cerr);
  return 2;
}
