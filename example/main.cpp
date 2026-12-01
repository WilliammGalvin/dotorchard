#include <iostream>
#include <orchard/dot.hpp>
#include <string_view>

namespace {

int usage() {
  std::cerr << "usage: example [--check] <schema.orchard> <document.orchard>\n";
  return 2;
}

} // namespace

int main(int argc, char **argv) {
  const char *schema_path = nullptr;
  const char *document_path = nullptr;
  bool check_only = false;

  for (int i = 1; i < argc; ++i) {
    if (std::string_view(argv[i]) == "--check") {
      check_only = true;
      continue;
    }

    if (!schema_path)
      schema_path = argv[i];
    else if (!document_path)
      document_path = argv[i];
    else
      return usage();
  }

  if (!schema_path || !document_path)
    return usage();

  orchard::dot::source_map map;
  auto doc = orchard::dot::load_verified(map, document_path, schema_path);
  if (!doc) {
    std::cerr << orchard::dot::render_all(doc.error(), map);
    return 1;
  }

  if (check_only)
    return 0;

  auto text = orchard::dot::write(*doc);
  if (!text) {
    std::cerr << orchard::dot::render(text.error(), map);
    return 1;
  }

  std::cout << *text;
  return 0;
}
