#include <gtest/gtest.h>

#include <fixtures.hpp>
#include <orchard/dot/base/file_io.hpp>
#include <string>

using namespace orchard::dot;

TEST(FileIoTest, ReadsFixtureFile) {
  auto text = read_text_file(test::fixture_path("valid/cherry.orchard"));
  ASSERT_TRUE(text.has_value());
  EXPECT_NE(text->find("name = \"cherry\";"), std::string::npos);
}

TEST(FileIoTest, ReportsMissingFile) {
  auto text = read_text_file(test::fixture_path("invalid/does-not-exist.orchard"));
  ASSERT_FALSE(text.has_value());
  EXPECT_EQ(text.error(), io_error::not_found);
}
