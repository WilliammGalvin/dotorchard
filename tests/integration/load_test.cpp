#include <gtest/gtest.h>

#include <fixtures.hpp>
#include <orchard/dot.hpp>
#include <string>
#include <utility>
#include <vector>

using namespace orchard::dot;

TEST(LoadTest, LoadsValidFixture) {
  source_map map;
  auto doc = load_path(map, test::fixture_path("valid/cherry.orchard"));
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  const auto *name = doc->as_table()->get("name");
  ASSERT_NE(name, nullptr);
  EXPECT_EQ(*name->as_string(), "cherry");
}

TEST(LoadTest, LoadsEmptyDocument) {
  source_map map;
  auto doc = load_path(map, test::fixture_path("valid/empty.orchard"));
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);
  EXPECT_TRUE(doc->as_table()->empty());
}

TEST(LoadTest, RejectsNonOrchardExtension) {
  source_map map;
  auto doc = load_path(map, test::fixture_path("valid/cherry.txt"));
  ASSERT_FALSE(doc.has_value());
  EXPECT_EQ(doc.error().code, diag_code::io_failure);
  EXPECT_NE(doc.error().message.find("not an Orchard file"), std::string::npos);
}

TEST(LoadTest, RejectsUppercaseExtension) {
  // The extension check is exactly ".orchard" (case-sensitive).
  source_map map;
  auto path = test::fixture_path("valid/cherry.orchard");
  path.replace_extension(".ORCHARD");
  auto doc = load_path(map, path);
  ASSERT_FALSE(doc.has_value());
  EXPECT_EQ(doc.error().code, diag_code::io_failure);
  EXPECT_NE(doc.error().message.find("not an Orchard file"), std::string::npos);
}

TEST(LoadTest, ParsesFromString) {
  source_map map;
  auto doc = parse_string(map, "<inline>", "value = 1;");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);
  EXPECT_EQ(*doc->as_table()->get("value")->as_int(), 1);
}

TEST(LoadTest, ReportsInvalidFixtureDiagnostics) {
  struct fixture_case {
    const char *path;
    diag_code code;
  };

  const fixture_case cases[] = {
      {"invalid/bad_number.orchard", diag_code::malformed_number},
      {"invalid/missing_semicolon.orchard", diag_code::expected_semicolon},
      {"invalid/stray_brace.orchard", diag_code::unexpected_token},
      {"invalid/unterminated_string.orchard", diag_code::unterminated_string},
  };

  for (const auto &test_case : cases) {
    source_map map;
    auto doc = load_path(map, test::fixture_path(test_case.path));
    ASSERT_FALSE(doc.has_value()) << test_case.path;
    EXPECT_EQ(doc.error().code, test_case.code) << test_case.path;
  }
}
