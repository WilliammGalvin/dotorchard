#include <gtest/gtest.h>

#include <generator.hpp>
#include <orchard/dot.hpp>
#include <string>

using namespace orchard::dot;

TEST(CodegenTest, DerivesRootNameFromSchemaStem) {
  EXPECT_EQ(codegen::default_root_name("cherry.schema"), "cherry");
  EXPECT_EQ(codegen::default_root_name("project.schema"), "project");
  EXPECT_EQ(codegen::default_root_name("my-project.schema"), "my_project");
}

TEST(CodegenTest, GeneratesStructsAndConverters) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
name: string;

class: string?;

class_: string?;

opt: int?;

ratio: number?;

target: table? {
  cpu: string;
}

deps: list? {
  of = "table";

  path: string;
}

extras: any?;

values: list?;

matrix: list? {
  of = "list";
}
)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  const auto header = codegen::generate_header(
      *s, {.root_name = "project", .namespace_name = "models"});

  EXPECT_NE(header.find("namespace models {"), std::string::npos);
  EXPECT_NE(header.find("struct project_target {"), std::string::npos);
  EXPECT_NE(header.find("struct project_deps {"), std::string::npos);
  EXPECT_NE(header.find("struct project {"), std::string::npos);

  EXPECT_NE(header.find("std::string name{};"), std::string::npos);
  EXPECT_NE(header.find("std::optional<std::string> class_{};"),
            std::string::npos);
  EXPECT_NE(header.find("std::optional<std::string> class__2{};"),
            std::string::npos);
  EXPECT_NE(header.find("std::optional<std::int64_t> opt{};"),
            std::string::npos);
  EXPECT_NE(header.find("std::optional<double> ratio{};"), std::string::npos);
  EXPECT_NE(header.find("std::optional<::orchard::dot::value> extras{};"),
            std::string::npos);
  EXPECT_NE(header.find("std::optional<std::vector<::orchard::dot::value>> "
                        "values{};"),
            std::string::npos);
  EXPECT_NE(header.find("std::optional<std::vector<std::vector<"
                        "::orchard::dot::value>>> matrix{};"),
            std::string::npos);
  EXPECT_NE(header.find("std::optional<std::vector<project_deps>> deps{};"),
            std::string::npos);

  EXPECT_NE(header.find("reader.required(\"name\", out.name);"),
            std::string::npos);
  EXPECT_NE(header.find("reader.optional(\"class\", out.class_);"),
            std::string::npos);
  EXPECT_NE(header.find("from_value_all(::orchard::dot::tag<project>"),
            std::string::npos);
  EXPECT_NE(header.find("from_value(::orchard::dot::tag<project>"),
            std::string::npos);
  EXPECT_NE(header.find("return reader.finish_all(std::move(out));"),
            std::string::npos);
}

TEST(CodegenTest, PropagatesAllowUnknownToGeneratedTables) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
allow_unknown = true;

target: table? {
  allow_unknown = true;

  cpu: string?;
}
)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  const auto header = codegen::generate_header(
      *s, {.root_name = "config", .namespace_name = ""});

  EXPECT_NE(header.find("reader.allow_unknown();"), std::string::npos);
  EXPECT_EQ(header.find("namespace"), std::string::npos);
}

TEST(CodegenTest, MapsAliasesAndEnumsToUnderlyingTypes) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
@type port int {
  min = 1;
  max = 65535;
}
@enum region { us_east, us_west }
proxy: port?;
home: region?;
primary: region;
)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  const auto header = codegen::generate_header(
      *s, {.root_name = "service", .namespace_name = ""});

  EXPECT_NE(header.find("std::optional<std::int64_t> proxy{};"),
            std::string::npos);
  EXPECT_NE(header.find("std::optional<std::string> home{};"),
            std::string::npos);
  EXPECT_NE(header.find("std::string primary{};"), std::string::npos);
  EXPECT_NE(header.find("reader.optional(\"proxy\", out.proxy);"),
            std::string::npos);
  EXPECT_NE(header.find("reader.required(\"primary\", out.primary);"),
            std::string::npos);
}

TEST(CodegenTest, MapsTimestampToString) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
created: timestamp;

updated: timestamp?;

stamps: list? {
  of = "timestamp";
}
)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  const auto header = codegen::generate_header(
      *s, {.root_name = "doc", .namespace_name = ""});

  EXPECT_NE(header.find("std::string created{};"), std::string::npos);
  EXPECT_NE(header.find("std::optional<std::string> updated{};"),
            std::string::npos);
  EXPECT_NE(header.find("std::optional<std::vector<std::string>> stamps{};"),
            std::string::npos);
  EXPECT_NE(header.find("reader.required(\"created\", out.created);"),
            std::string::npos);
}
