#include <gtest/gtest.h>

#include <orchard/dot.hpp>
#include <string>

using namespace orchard::dot;

TEST(DiagnosticTest, RenderIncludesSourceLineAndCaret) {
  source_map map;
  auto doc = parse_string(map, "<test>", "a = 1\n");
  ASSERT_FALSE(doc.has_value());

  const auto text = render(doc.error(), map);
  EXPECT_NE(text.find("a = 1"), std::string::npos);
  EXPECT_NE(text.find("^"), std::string::npos);
  EXPECT_NE(text.find("expected ';'"), std::string::npos);
}

TEST(DiagnosticTest, RenderAllJoinsDiagnostics) {
  source_map map;
  auto doc = parse_string(map, "<test>", "a = 1\n");
  ASSERT_FALSE(doc.has_value());

  const auto text = render_all(diagnostics{doc.error()}, map);
  EXPECT_NE(text.find("error:"), std::string::npos);
  EXPECT_NE(text.find("a = 1"), std::string::npos);
}

TEST(DiagnosticTest, WarningRendersWithoutCountingAsError) {
  source_map map;
  auto id = map.add("<test>", "a = 1;");
  ASSERT_TRUE(id.has_value());

  auto warning = make_warning(diag_code::redundant_directive,
                              source_span{*id, 0, 1}, "remove the directive");
  EXPECT_EQ(warning.level, severity::warning);
  EXPECT_EQ(warning.code, diag_code::redundant_directive);
  EXPECT_FALSE(has_errors(diagnostics{warning}));
  EXPECT_EQ(code_name(diag_code::redundant_directive), "redundant_directive");

  const auto text = render(warning, map);
  EXPECT_NE(text.find("warning:"), std::string::npos);
  EXPECT_NE(text.find("[redundant_directive]"), std::string::npos);
  EXPECT_NE(text.find("^"), std::string::npos);
}

TEST(DiagnosticTest, NamesInvalidTimestampCode) {
  EXPECT_EQ(code_name(diag_code::invalid_timestamp), "invalid_timestamp");
  EXPECT_EQ(default_message(diag_code::invalid_timestamp), "invalid timestamp");
}
