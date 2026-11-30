#include <iostream>
#include <orchard/dot.hpp>

namespace {

int usage() {
  std::cerr << "usage: example <schema.orchard> <document.orchard>\n";
  return 2;
}

} // namespace

int main(int argc, char **argv) {
  if (argc != 3)
    return usage();

  orchard::dot::source_map map;
  auto doc = orchard::dot::load_verified(map, argv[2], argv[1]);
  if (!doc) {
    std::cerr << orchard::dot::render_all(doc.error(), map);
    return 1;
  }

  auto text = orchard::dot::write(*doc);
  if (!text) {
    std::cerr << orchard::dot::render(text.error(), map);
    return 1;
  }

  std::cout << *text;
  return 0;
}
