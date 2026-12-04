#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <orchard/dot.hpp>
#include <string>
#include <utility>

namespace orchard::dot::test {

struct model {
  std::string name;
  std::int64_t version{};
};

convert_result<model> from_value(tag<model>, const value &v) {
  table_reader reader(v);
  model m;
  reader.required("name", m.name).required("version", m.version);
  return reader.finish(std::move(m));
}

struct all_model {
  std::string name;
  std::int64_t version{};
};

convert_result_all<all_model> from_value_all(tag<all_model>, const value &v) {
  table_reader reader(v);
  all_model m;
  reader.required("name", m.name).required("version", m.version);
  return reader.finish_all(std::move(m));
}

} // namespace orchard::dot::test

namespace {

using namespace orchard::dot;
using orchard::dot::test::model;

class PipelineTest : public ::testing::Test {
protected:
  std::filesystem::path dir;

  void SetUp() override {
    dir = std::filesystem::temp_directory_path() / "orchard_pipeline_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
  }

  void TearDown() override { std::filesystem::remove_all(dir); }

  void write(const std::string &name, const std::string &text) {
    std::ofstream out(dir / name, std::ios::binary);
    ASSERT_TRUE(out.is_open());
    out << text;
  }
};

TEST_F(PipelineTest, AppliesDefaultsAndValidates) {
  write("doc.schema.orchard", R"(
fields {
  name: string;

  level: int? {
    default = 2;
  }
}
)");
  write("doc.orchard", "name = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);

  const auto *level = doc->root.as_table()->get("level");
  ASSERT_NE(level, nullptr);
  ASSERT_NE(level->as_int(), nullptr);
  EXPECT_EQ(*level->as_int(), 2);
}

TEST_F(PipelineTest, ReturnsValidationDiagnostics) {
  write("doc.schema.orchard", R"(
fields {
  name: string;
}
)");
  write("doc.orchard", "name = 1;\nextra = 2;");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_FALSE(doc.has_value());
  ASSERT_EQ(doc.error().size(), 2u);
  EXPECT_EQ(doc.error()[0].code, diag_code::type_mismatch);
  EXPECT_EQ(doc.error()[1].code, diag_code::unknown_key);

  const auto text = render_all(doc.error(), map);
  EXPECT_NE(text.find("type_mismatch"), std::string::npos);
  EXPECT_NE(text.find("name = 1"), std::string::npos);
  EXPECT_NE(text.find("unknown key 'extra'"), std::string::npos);
}

TEST_F(PipelineTest, ReturnsSchemaDiagnostics) {
  write("doc.schema.orchard", "fields { name: wat; }");
  write("doc.orchard", "name = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_FALSE(doc.has_value());
  ASSERT_FALSE(doc.error().empty());
  EXPECT_EQ(doc.error().front().code, diag_code::invalid_schema);
}

TEST_F(PipelineTest, LoadModelConvertsAfterValidation) {
  write("doc.schema.orchard", R"(
fields {
  name: string;

  version: int;
}
)");
  write("doc.orchard", "name = \"cherry\";\nversion = 3;");

  source_map map;
  auto result = load_model<model>(map, dir / "doc.orchard");
  ASSERT_TRUE(result.has_value()) << render_all(result.error(), map);
  EXPECT_EQ(result->model.name, "cherry");
  EXPECT_EQ(result->model.version, 3);
}

TEST_F(PipelineTest, LoadModelAllReturnsAggregatedConversionErrors) {
  write("doc.schema.orchard", R"(
fields {
  name: string?;

  version: int?;
}
)");
  write("doc.orchard", "");

  source_map map;
  auto result = load_model_all<orchard::dot::test::all_model>(
      map, dir / "doc.orchard");
  ASSERT_FALSE(result.has_value());
  ASSERT_EQ(result.error().size(), 2u);
  EXPECT_EQ(result.error()[0].code, diag_code::missing_key);
  EXPECT_EQ(result.error()[1].code, diag_code::missing_key);
}

TEST_F(PipelineTest, LoadModelPropagatesRedundantDirectiveWarning) {
  write("doc.schema.orchard", R"(
fields {
  name: string;

  version: int;
}
)");
  write("doc.orchard",
        "@schema \"doc.schema.orchard\"\nname = \"cherry\";\nversion = 3;");

  source_map map;
  auto result = load_model<model>(map, dir / "doc.orchard");
  ASSERT_TRUE(result.has_value()) << render_all(result.error(), map);
  EXPECT_EQ(result->model.name, "cherry");
  ASSERT_EQ(result->warnings.size(), 1u);
  EXPECT_EQ(result->warnings[0].code, diag_code::redundant_directive);
}

TEST_F(PipelineTest, LoadModelStringOverloadUsesDirective) {
  source_map map;
  auto result = load_model<model>(map, "<inline>",
                                  "@no-schema\nname = \"cherry\";\nversion = 3;");
  ASSERT_TRUE(result.has_value()) << render_all(result.error(), map);
  EXPECT_EQ(result->model.name, "cherry");
  EXPECT_EQ(result->model.version, 3);
}

TEST_F(PipelineTest, LoadModelAllStringOverloadAggregatesErrors) {
  source_map map;
  auto result = load_model_all<orchard::dot::test::all_model>(
      map, "<inline>", "@no-schema\n");
  ASSERT_FALSE(result.has_value());
  ASSERT_EQ(result.error().size(), 2u);
  EXPECT_EQ(result.error()[0].code, diag_code::missing_key);
  EXPECT_EQ(result.error()[1].code, diag_code::missing_key);
}

} // namespace
