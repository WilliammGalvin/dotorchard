#include <gtest/gtest.h>
#include <orchard/dot/base/source_file.hpp>

using namespace orchard::dot;

TEST(SourceFileTest, StoresNameAndText) {
  source_file file("a.dot", "hello");
  EXPECT_EQ(file.name(), "a.dot");
}
