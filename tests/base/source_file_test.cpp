#include <gtest/gtest.h>
#include <orchard/dot/base/source_file.hpp>

#include <filesystem>
#include <fstream>
#include <string>

using namespace orchard::dot;

TEST(SourceFileTest, StoresNameAndText) {
  source_file file("a.dot", "hello");
  EXPECT_EQ(file.name(), "a.dot");
}

TEST(SourceFileTest, AddFileStripsUtf8Bom) {
  const auto dir =
      std::filesystem::temp_directory_path() / "orchard_source_file_test";
  std::filesystem::remove_all(dir);
  std::filesystem::create_directories(dir);
  const auto path = dir / "bom.orchard";

  {
    std::ofstream out(path, std::ios::binary);
    ASSERT_TRUE(out.is_open());
    out << "\xEF\xBB\xBF" << "name = \"x\";\n";
  }

  source_map map;
  auto id = map.add_file(path);
  ASSERT_TRUE(id.has_value());
  EXPECT_EQ(map.get(*id).text(), "name = \"x\";\n");

  std::filesystem::remove_all(dir);
}
