#include <gtest/gtest.h>

#include <limits>
#include <orchard/dot.hpp>
#include <string>
#include <utility>

using namespace orchard::dot;

TEST(WriterTest, WritesScalarsAndPreservesOrder) {
  table root;
  root.set("name", "cherry")
      .set("version", 1)
      .set("enabled", true)
      .set("ratio", 0.5);

  auto text = write(value(std::move(root)));
  ASSERT_TRUE(text.has_value());

  EXPECT_EQ(*text, "name = \"cherry\";\n"
                   "version = 1;\n"
                   "enabled = true;\n"
                   "ratio = 0.5;\n");
}

TEST(WriterTest, WritesNestedTables) {
  table root;
  table target;
  target.set("cpu", "x");
  root.set("target", std::move(target));

  auto text = write(value(std::move(root)));
  ASSERT_TRUE(text.has_value());

  EXPECT_EQ(*text, "target {\n"
                   "  cpu = \"x\";\n"
                   "}\n");
}

TEST(WriterTest, WritesEmptyTableInline) {
  table root;
  root.set("empty", table{});

  auto text = write(value(std::move(root)));
  ASSERT_TRUE(text.has_value());

  EXPECT_EQ(*text, "empty { }\n");
}

TEST(WriterTest, WritesInlineList) {
  table root;
  root.set("features", value_list{"a", "b"});

  auto text = write(value(std::move(root)));
  ASSERT_TRUE(text.has_value());

  EXPECT_EQ(*text, "features = [\"a\", \"b\"];\n");
}

TEST(WriterTest, WrapsLongList) {
  table root;
  root.set("values", value_list{"long-one", "long-two"});

  write_options options;
  options.max_inline_width = 10;

  auto text = write(value(std::move(root)), options);
  ASSERT_TRUE(text.has_value());

  EXPECT_EQ(*text, "values = [\n"
                   "  \"long-one\",\n"
                   "  \"long-two\",\n"
                   "];\n");
}

TEST(WriterTest, EscapesStrings) {
  table root;
  root.set("value", std::string("line\n\t\"\\\0", 9));

  auto text = write(value(std::move(root)));
  ASSERT_TRUE(text.has_value());

  EXPECT_NE(text->find("\\n"), std::string::npos);
  EXPECT_NE(text->find("\\t"), std::string::npos);
  EXPECT_NE(text->find("\\\""), std::string::npos);
  EXPECT_NE(text->find("\\\\"), std::string::npos);
  EXPECT_NE(text->find("\\0"), std::string::npos);
}

TEST(WriterTest, RejectsNonTableRoot) {
  value root = value_list{1, 2};

  auto text = write(root);
  ASSERT_FALSE(text.has_value());
  EXPECT_EQ(text.error().code, diag_code::root_not_table);
}

TEST(WriterTest, RejectsInvalidKey) {
  table root;
  root.set("bad key", 1);

  auto text = write(value(std::move(root)));
  ASSERT_FALSE(text.has_value());
  EXPECT_EQ(text.error().code, diag_code::invalid_key);
}

TEST(WriterTest, RejectsNonFiniteFloat) {
  table root;
  root.set("value", std::numeric_limits<double>::infinity());

  auto text = write(value(std::move(root)));
  ASSERT_FALSE(text.has_value());
  EXPECT_EQ(text.error().code, diag_code::non_finite_float);
}
