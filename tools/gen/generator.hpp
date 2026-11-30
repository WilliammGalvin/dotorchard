#pragma once

#include <orchard/dot/schema/schema.hpp>
#include <string>

namespace orchard::dot::codegen {

struct options {
  std::string root_name;
  std::string namespace_name;
};

[[nodiscard]] std::string generate_header(const schema &s,
                                          const options &opts);

[[nodiscard]] std::string default_root_name(const std::string &file_stem);

} // namespace orchard::dot::codegen
