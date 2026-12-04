#include <iostream>
#include <orchard/dot.hpp>
#include <string_view>

namespace {

int usage() {
  std::cerr << "usage: example [--check] <document.orchard>\n";
  return 2;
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
      std::cout << "usage: example [--check] <document.orchard>\n";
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
  auto doc = orchard::dot::load(map, document_path);
  if (!doc) {
    std::cerr << orchard::dot::render_all(doc.error(), map);
    return 1;
  }

  if (!doc->warnings.empty())
    std::cerr << orchard::dot::render_all(doc->warnings, map);

  if (check_only)
    return 0;

  auto text = orchard::dot::write(doc->contents);
  if (!text) {
    std::cerr << orchard::dot::render(text.error(), map);
    return 1;
  }

  std::cout << *text;
  return 0;
}
