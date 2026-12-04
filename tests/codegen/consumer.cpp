#include "cherry_model.hpp"

#include <iostream>

int main(int argc, char **argv) {
  if (argc != 2) {
    std::cerr << "usage: codegen_consumer <document>\n";
    return 2;
  }

  orchard::dot::source_map map;
  auto model = orchard::dot::load_model_all<generated::cherry>(map, argv[1]);
  if (!model) {
    std::cerr << orchard::dot::render_all(model.error(), map);
    return 1;
  }

  if (model->model.name != "cherry" || model->model.version != 1)
    return 1;

  if (!model->model.target || model->model.target->cpu != "znver4")
    return 1;

  if (!model->model.features || model->model.features->size() != 2)
    return 1;

  std::cout << model->model.name << '\n';
  return 0;
}
