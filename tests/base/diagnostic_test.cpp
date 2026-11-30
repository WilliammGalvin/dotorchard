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
