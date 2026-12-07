// dotorchard: single CLI for .orchard documents and schemas, built on petal.
//
// The interface is declared in dotorchard.cli.orchard and generated at build
// time; the handlers below implement it with orchard::dot (plus
// orchard_codegen for `gen` and orchard_lsp for `lsp`).

#include <algorithm>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <orchard/dot.hpp>
#include <orchard/dot/version.hpp>
#include <cstdlib>
#include <petal/petal.hpp>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

#include "dotorchard.cli.hpp"
#include "generator.hpp"
#include "server.hpp"

namespace {

namespace dot = orchard::dot;

bool stdout_is_tty() {
#if defined(_WIN32)
  return _isatty(_fileno(stdout)) != 0;
#else
  return ::isatty(STDOUT_FILENO) != 0;
#endif
}

bool use_color() {
  if (std::getenv("NO_COLOR") != nullptr)
    return false;
  if (const char *term = std::getenv("TERM");
      term != nullptr && std::string_view(term) == "dumb")
    return false;
  return stdout_is_tty();
}

std::string paint(std::string_view text, std::string_view code) {
  if (!use_color())
    return std::string(text);
  return "\033[" + std::string(code) + "m" + std::string(text) + "\033[0m";
}

std::string green(std::string_view text) { return paint(text, "32"); }

std::string red(std::string_view text) { return paint(text, "31"); }

bool is_schema_path(const dot::file_path &path) {
  const std::string name = path.filename().string();
  constexpr std::string_view suffix = ".schema.orchard";
  return name.size() > suffix.size() && name.ends_with(suffix);
}

std::string read_stdin() {
  return std::string(std::istreambuf_iterator<char>(std::cin),
                     std::istreambuf_iterator<char>());
}

bool parse_levels(std::string_view text, int &out) {
  if (text.empty())
    return false;
  int value = 0;
  const char *first = text.data();
  const char *last = text.data() + text.size();
  const auto [ptr, ec] = std::from_chars(first, last, value);
  if (ec != std::errc() || ptr != last || value < 1)
    return false;
  out = value;
  return true;
}

/// \brief Validates one file: schemas via `load_schema`, documents via
/// `load()`. Diagnostics and warnings go to stderr; verbose confirmations
/// go to stdout. \returns true when the file is valid.
bool check_one_file(const std::filesystem::path &file, bool verbose) {
  dot::source_map map;
  if (is_schema_path(dot::file_path(file))) {
    auto schema = dot::load_schema(map, dot::file_path(file));
    if (!schema) {
      std::cerr << dot::render_all(schema.error(), map);
      return false;
    }
    if (verbose)
      std::cout << green("\u2713 " + file.string() + ": valid schema")
                << '\n';
    return true;
  }

  auto doc = dot::load(map, dot::file_path(file));
  if (!doc) {
    std::cerr << dot::render_all(doc.error(), map);
    return false;
  }
  if (!doc->warnings.empty())
    std::cerr << dot::render_all(doc->warnings, map);
  if (verbose)
    std::cout << green("\u2713 " + file.string()) << '\n';
  return true;
}

int validate_recursive(const std::string &start, bool verbose, int max_depth) {
  namespace fs = std::filesystem;
  std::error_code ec;
  const fs::path start_path(start);

  if (!fs::exists(start_path, ec) || ec) {
    std::cerr << "cannot scan " << start << ": no such file or directory\n";
    return 1;
  }

  std::vector<fs::path> files;
  if (fs::is_regular_file(start_path, ec) && !ec) {
    if (!dot::is_orchard_path(dot::file_path(start_path))) {
      std::cerr << "cannot scan " << start << ": not an .orchard file\n";
      return 1;
    }
    files.push_back(start_path);
  } else {
    fs::recursive_directory_iterator it(
        start_path, fs::directory_options::skip_permission_denied, ec);
    if (ec) {
      std::cerr << "cannot scan " << start << ": " << ec.message() << '\n';
      return 1;
    }
    const fs::recursive_directory_iterator end;
    for (; it != end; it.increment(ec)) {
      if (ec) {
        std::cerr << "cannot scan " << start << ": " << ec.message() << '\n';
        break;
      }
      if (max_depth >= 0 && it.depth() > max_depth) {
        it.disable_recursion_pending();
        continue;
      }
      if (!it->is_regular_file(ec) || ec)
        continue;
      if (!dot::is_orchard_path(dot::file_path(it->path())))
        continue;
      files.push_back(it->path());
    }
    std::sort(files.begin(), files.end());
  }

  if (files.empty()) {
    std::cout << "no .orchard files found under " << start << '\n';
    return 0;
  }

  std::size_t failed = 0;
  for (const auto &file : files) {
    if (!check_one_file(file, verbose))
      ++failed;
  }

  const std::size_t total = files.size();
  const std::string unit = (total == 1) ? "file" : "files";
  if (failed == 0) {
    std::cout << green("\u2713 " + std::to_string(total) + " " + unit +
                       " validated")
              << '\n';
    return 0;
  }
  std::cout << red("\u2717 " + std::to_string(failed) + " of " +
                   std::to_string(total) + " " + unit + " invalid")
            << '\n';
  return 1;
}

} // namespace

namespace dotorchard_cli {

int cmd_validate(const petal::command_context &ctx) {
  const auto positionals = ctx.positionals();
  if (positionals.empty())
    return petal::exit_usage;

  const std::string input{positionals[0]};
  const bool verbose = ctx.flag("verbose");
  bool recursive = ctx.flag("recursive");
  int levels = -1;
  if (const auto raw = ctx.value("levels")) {
    if (!parse_levels(*raw, levels)) {
      std::cerr << "invalid levels: " << *raw << '\n';
      return petal::exit_usage;
    }
    recursive = true;
  }

  if (recursive) {
    if (input == "-") {
      std::cerr << "cannot combine -r with - (stdin)\n";
      return petal::exit_usage;
    }
    const int max_depth = (levels < 0) ? -1 : levels - 1;
    return validate_recursive(input, verbose, max_depth);
  }

  dot::source_map map;
  if (input == "-") {
    // String loads resolve `@schema` against the working directory and
    // have no sibling default; custom tags fail closed without a host
    // resolver, which this CLI does not supply.
    auto doc = dot::load(map, "<stdin>", read_stdin());
    if (!doc) {
      std::cerr << dot::render_all(doc.error(), map);
      return 1;
    }
    if (!doc->warnings.empty())
      std::cerr << dot::render_all(doc->warnings, map);
    if (verbose) {
      const std::string status =
          (doc->directive.kind == dot::schema_directive_kind::no_schema)
              ? "\u2713 valid (no schema)"
              : "\u2713 schema validated";
      std::cout << green(status) << '\n';
      auto text = dot::write_document(doc->directive, doc->contents);
      if (!text) {
        std::cerr << dot::render(text.error(), map);
        return 1;
      }
      std::cout << *text;
    }
    return 0;
  }

  const dot::file_path path = input;
  if (is_schema_path(path)) {
    auto schema = dot::load_schema(map, path);
    if (!schema) {
      std::cerr << dot::render_all(schema.error(), map);
      return 1;
    }
    if (verbose)
      std::cout << green("\u2713 " + input + ": valid schema") << '\n';
    return 0;
  }

  auto doc = dot::load(map, path);
  if (!doc) {
    std::cerr << dot::render_all(doc.error(), map);
    return 1;
  }
  if (!doc->warnings.empty())
    std::cerr << dot::render_all(doc->warnings, map);
  if (verbose) {
    const std::string status =
        (doc->directive.kind == dot::schema_directive_kind::no_schema)
            ? "\u2713 valid (no schema)"
            : "\u2713 schema validated";
    std::cout << green(status) << '\n';
    auto text = dot::write_document(doc->directive, doc->contents);
    if (!text) {
      std::cerr << dot::render(text.error(), map);
      return 1;
    }
    std::cout << *text;
  }
  return 0;
}

int cmd_gen(const petal::command_context &ctx) {
  const auto positionals = ctx.positionals();
  if (positionals.empty())
    return petal::exit_usage;

  const std::filesystem::path schema_path{std::string(positionals[0])};

  std::string root_name;
  if (const auto name = ctx.value("name"))
    root_name = std::string(*name);

  std::string namespace_name;
  if (const auto space = ctx.value("namespace"))
    namespace_name = std::string(*space);

  std::optional<std::filesystem::path> output_path;
  if (const auto out = ctx.value("output"))
    output_path = std::string(*out);

  dot::source_map map;
  auto schema = dot::load_schema(map, schema_path);
  if (!schema) {
    std::cerr << dot::render_all(schema.error(), map);
    return 1;
  }

  if (root_name.empty())
    root_name =
        dot::codegen::default_root_name(schema_path.stem().string());

  const auto header = dot::codegen::generate_header(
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

int cmd_lsp(const petal::command_context &) {
  orchard_lsp::Server server;
  return server.run();
}

} // namespace dotorchard_cli

int main(int argc, char **argv) { return dotorchard_cli::run(argc, argv); }
