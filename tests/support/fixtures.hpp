#pragma once

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace orchard::dot::test {

inline std::filesystem::path fixture_path(const std::string &rel) {
  return std::filesystem::path{ORCHARD_TEST_DATA_DIR} / rel;
}

inline std::string read_fixture(const std::string &rel) {
  std::ifstream in(fixture_path(rel), std::ios::binary);
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

} // namespace orchard::dot::test
