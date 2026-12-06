#include <expected>
#include <iostream>
#include <iterator>
#include <orchard/dot.hpp>
#include <string>
#include <string_view>

namespace {

int usage() {
  std::cerr << "usage: example [--check] (<document.orchard> | -)\n"
            << "  - reads the document from standard input\n";
  return 2;
}

std::string read_stdin() {
  return std::string(std::istreambuf_iterator<char>(std::cin),
                     std::istreambuf_iterator<char>());
}

} // namespace

int main(int argc, char **argv) {
  const char *document_path = nullptr;
  bool check_only = false;

  for (int i = 1; i < argc; ++i) {
    if (std::string_view(argv[i]) == "--check") {
      check_only = true;
      continue;
    }

    if (std::string_view(argv[i]) == "-h" ||
        std::string_view(argv[i]) == "--help") {
      std::cout << "usage: example [--check] (<document.orchard> | -)\n"
                << "  - reads the document from standard input\n";
      return 0;
    }

    if (!document_path)
      document_path = argv[i];
    else
      return usage();
  }

  if (!document_path)
    return usage();

  orchard::dot::source_map map;
  std::expected<orchard::dot::loaded_document, orchard::dot::diagnostics> doc;
  if (std::string_view(document_path) == "-") {
    // String loads resolve `@schema` against the working directory and
    // have no sibling default; custom tags fail closed without a host
    // resolver, which this CLI does not supply.
    doc = orchard::dot::load(map, "<stdin>", read_stdin());
  } else {
    doc = orchard::dot::load(map, document_path);
  }
  if (!doc) {
    std::cerr << orchard::dot::render_all(doc.error(), map);
    return 1;
  }

  if (!doc->warnings.empty())
    std::cerr << orchard::dot::render_all(doc->warnings, map);

  if (check_only)
    return 0;

  // The directive is re-emitted so the printed document reloads as-is.
  auto text = orchard::dot::write_document(doc->directive, doc->contents);
  if (!text) {
    std::cerr << orchard::dot::render(text.error(), map);
    return 1;
  }

  std::cout << *text;
  return 0;
}
