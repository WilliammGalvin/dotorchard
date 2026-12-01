#include "cherry_model.hpp"

#include <iostream>

int main(int argc, char **argv) {
  if (argc != 3) {
    std::cerr << "usage: codegen_consumer <schema> <document>\n";
    return 2;
  }

  orchard::dot::source_map map;
  auto model =
      orchard::dot::load_model_all<generated::cherry>(map, argv[2], argv[1]);
  if (!model) {
    std::cerr << orchard::dot::render_all(model.error(), map);
    return 1;
  }

  if (model->name != "cherry" || model->version != 1)
    return 1;

  if (!model->target || model->target->cpu != "znver4")
    return 1;

  if (!model->features || model->features->size() != 2)
    return 1;

  std::cout << model->name << '\n';
  return 0;
}
