#include <gtest/gtest.h>

#include <orchard/dot.hpp>
#include <orchard/dot/syntax/parser.hpp>
#include <string>
#include <vector>

using namespace orchard::dot;

TEST(ParserTest, ParsesScalarsAndContainers) {
  source_map map;
  auto doc = parse_string(map, "<test>", R"(
string = "x";
integer = 1;
floating = 1.5;
truth = true;
falsehood = false;
list = [1, 2,];
table = { a = 1; };
)");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  const auto &root = *doc->as_table();
  ASSERT_NE(root.get("string"), nullptr);
  EXPECT_EQ(*root.get("string")->as_string(), "x");
  EXPECT_EQ(*root.get("integer")->as_int(), 1);
  EXPECT_DOUBLE_EQ(*root.get("floating")->as_float(), 1.5);
  EXPECT_TRUE(*root.get("truth")->as_bool());
  EXPECT_FALSE(*root.get("falsehood")->as_bool());

  const auto *list = root.get("list")->as_list();
  ASSERT_NE(list, nullptr);
  EXPECT_EQ(list->size(), 2u);

  const auto *table = root.get("table")->as_table();
  ASSERT_NE(table, nullptr);
  EXPECT_EQ(*table->get("a")->as_int(), 1);
}

TEST(ParserTest, ParsesSectionShorthand) {
  source_map map;
  auto doc = parse_string(map, "<test>", R"(
target {
  cpu = "x";
}
)");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  const auto *target = doc->as_table()->get("target")->as_table();
  ASSERT_NE(target, nullptr);
  EXPECT_EQ(*target->get("cpu")->as_string(), "x");
}

TEST(ParserTest, ParsesFloatExponent) {
  source_map map;
  auto doc = parse_string(map, "<test>", "value = -2.5e3;");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  EXPECT_DOUBLE_EQ(*doc->as_table()->get("value")->as_float(), -2500.0);
}

TEST(ParserTest, PreservesInsertionOrder) {
  source_map map;
  auto doc = parse_string(map, "<test>", "b = 1; a = 2; c = 3;");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  std::vector<std::string> keys;
  for (const auto &entry : *doc->as_table())
    keys.push_back(entry.key);

  EXPECT_EQ(keys, (std::vector<std::string>{"b", "a", "c"}));
}

TEST(ParserTest, RejectsEmptyTokenStream) {
  auto doc = parse(std::span<const token>{});
  ASSERT_FALSE(doc.has_value());
  EXPECT_EQ(doc.error().code, diag_code::unexpected_token);
}

TEST(ParserTest, RejectsDuplicateKey) {
  source_map map;
  auto doc = parse_string(map, "<test>", "a = 1; a = 2;");
  ASSERT_FALSE(doc.has_value());
  EXPECT_EQ(doc.error().code, diag_code::duplicate_key);
}

TEST(ParserTest, RejectsMissingSemicolon) {
  source_map map;
  auto doc = parse_string(map, "<test>", "a = 1");
  ASSERT_FALSE(doc.has_value());
  EXPECT_EQ(doc.error().code, diag_code::expected_semicolon);
}

TEST(ParserTest, RejectsMissingValue) {
  source_map map;
  auto doc = parse_string(map, "<test>", "a = ;");
  ASSERT_FALSE(doc.has_value());
  EXPECT_EQ(doc.error().code, diag_code::expected_value);
}

TEST(ParserTest, RejectsUnclosedTable) {
  source_map map;
  auto doc = parse_string(map, "<test>", "a { b = 1;");
  ASSERT_FALSE(doc.has_value());
  EXPECT_EQ(doc.error().code, diag_code::unexpected_token);
}

TEST(ParserTest, RejectsUnclosedList) {
  source_map map;
  auto doc = parse_string(map, "<test>", "a = [1, 2;");
  ASSERT_FALSE(doc.has_value());
  EXPECT_EQ(doc.error().code, diag_code::unexpected_token);
}

TEST(ParserTest, RejectsIntegerOverflow) {
  source_map map;
  auto doc = parse_string(map, "<test>", "a = 9223372036854775808;");
  ASSERT_FALSE(doc.has_value());
  EXPECT_EQ(doc.error().code, diag_code::integer_overflow);
}

TEST(ParserTest, RejectsFloatOutOfRange) {
  source_map map;
  auto doc = parse_string(map, "<test>", "a = 1e999;");
  ASSERT_FALSE(doc.has_value());
  EXPECT_EQ(doc.error().code, diag_code::float_out_of_range);
}

TEST(ParserTest, RejectsSchemaDeclarationSyntax) {
  source_map map;
  auto doc = parse_string(map, "<test>", "name: string;");
  ASSERT_FALSE(doc.has_value());
  EXPECT_EQ(doc.error().code, diag_code::unexpected_token);
  EXPECT_NE(doc.error().message.find("'=' or '{' after key"),
            std::string::npos);
}

TEST(ParserTest, RejectsExcessiveNesting) {
  std::string text;
  for (int i = 0; i < max_nesting_depth + 2; ++i)
    text += "a {";

  for (int i = 0; i < max_nesting_depth + 2; ++i)
    text += "}";

  source_map map;
  auto doc = parse_string(map, "<test>", std::move(text));
  ASSERT_FALSE(doc.has_value());
  EXPECT_EQ(doc.error().code, diag_code::nesting_too_deep);
}
