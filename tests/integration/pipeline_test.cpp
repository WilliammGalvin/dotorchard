#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <orchard/dot.hpp>
#include <orchard/dot/schema/schema.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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
name: string;

level: int? {
  default = 2;
}
)");
  write("doc.orchard", "name = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);

  const auto *level = doc->contents.get("level");
  ASSERT_NE(level, nullptr);
  ASSERT_NE(level->as_int(), nullptr);
  EXPECT_EQ(*level->as_int(), 2);
}

TEST_F(PipelineTest, LoadsTimestampThroughImportedSchema) {
  write("common.schema.orchard", R"(
pub deployed_at: timestamp? {
  default = "2026-12-06T13:00:00Z";
}
)");
  write("doc.schema.orchard",
        "@import \"common.schema.orchard\";\nname: string;\n");
  write("doc.orchard",
        "name = \"x\";\ndeployed_at = \"2026-12-07T09:30:00+02:00\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);

  const auto *stamp = doc->contents.get("deployed_at");
  ASSERT_NE(stamp, nullptr);
  ASSERT_NE(stamp->as_string(), nullptr);
  EXPECT_EQ(*stamp->as_string(), "2026-12-07T09:30:00+02:00");
}

TEST_F(PipelineTest, AppliesImportedTimestampDefault) {
  write("common.schema.orchard", R"(
pub deployed_at: timestamp? {
  default = "2026-12-06T13:00:00Z";
}
)");
  write("doc.schema.orchard",
        "@import \"common.schema.orchard\";\nname: string;\n");
  write("doc.orchard", "name = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);

  const auto *stamp = doc->contents.get("deployed_at");
  ASSERT_NE(stamp, nullptr);
  ASSERT_NE(stamp->as_string(), nullptr);
  EXPECT_EQ(*stamp->as_string(), "2026-12-06T13:00:00Z");
}

TEST_F(PipelineTest, RejectsBadTimestampOnLoad) {
  write("doc.schema.orchard", "when: timestamp?;");
  write("doc.orchard", "when = \"2026-13-01T00:00:00Z\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_FALSE(doc.has_value());
  ASSERT_FALSE(doc.error().empty());
  EXPECT_EQ(doc.error().front().code, diag_code::invalid_timestamp);
}

TEST_F(PipelineTest, ReturnsValidationDiagnostics) {
  write("doc.schema.orchard", R"(
name: string;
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
  write("doc.schema.orchard", "name: wat;");
  write("doc.orchard", "name = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_FALSE(doc.has_value());
  ASSERT_FALSE(doc.error().empty());
  EXPECT_EQ(doc.error().front().code, diag_code::invalid_schema);
}

TEST_F(PipelineTest, LoadModelConvertsAfterValidation) {
  write("doc.schema.orchard", R"(
name: string;

version: int;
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
name: string?;

version: int?;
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
name: string;

version: int;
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

TEST_F(PipelineTest, LoadModelWithCustomDirectiveResolver) {
  write("doc.orchard", "@cherry\nname = \"cherry\";\nversion = 3;");

  source_map map;
  auto parsed = parse_schema(map, "<cherry-schema>", R"(
name: string;
version: int;
)");
  ASSERT_TRUE(parsed.has_value()) << render_all(parsed.error(), map);

  auto result = load_model<model>(
      map, dir / "doc.orchard",
      [&](std::string_view tag, const file_path &) -> std::optional<schema> {
        if (tag == "cherry")
          return *parsed;

        return std::nullopt;
      });
  ASSERT_TRUE(result.has_value()) << render_all(result.error(), map);
  EXPECT_EQ(result->model.name, "cherry");
  EXPECT_EQ(result->model.version, 3);
}

TEST_F(PipelineTest, LoadModelStringOverloadWithCustomDirectiveResolver) {
  source_map map;
  auto parsed = parse_schema(map, "<cherry-schema>", R"(
name: string;
version: int;
)");
  ASSERT_TRUE(parsed.has_value()) << render_all(parsed.error(), map);

  auto result = load_model<model>(
      map, "<inline>", "@cherry\nname = \"cherry\";\nversion = 3;",
      [&](std::string_view tag, const file_path &document)
          -> std::expected<std::optional<schema>, diagnostics> {
        EXPECT_EQ(tag, "cherry");
        EXPECT_TRUE(document.empty());
        return *parsed;
      });
  ASSERT_TRUE(result.has_value()) << render_all(result.error(), map);
  EXPECT_EQ(result->model.name, "cherry");
  EXPECT_EQ(result->model.version, 3);
  EXPECT_EQ(result->directive.kind, schema_directive_kind::custom);
  EXPECT_EQ(result->directive.tag, "cherry");
}

TEST_F(PipelineTest, LoadModelAllStringOverloadWithCustomDirectiveResolver) {
  source_map map;
  auto parsed = parse_schema(map, "<cherry-schema>", R"(
name: string;
version: int;
)");
  ASSERT_TRUE(parsed.has_value()) << render_all(parsed.error(), map);

  auto result = load_model_all<orchard::dot::test::all_model>(
      map, "<inline>", "@cherry\nname = \"cherry\";\nversion = 3;",
      [&](std::string_view tag, const file_path &)
          -> std::expected<std::optional<schema>, diagnostics> {
        if (tag == "cherry")
          return *parsed;

        return std::nullopt;
      });
  ASSERT_TRUE(result.has_value()) << render_all(result.error(), map);
  EXPECT_EQ(result->model.name, "cherry");
  EXPECT_EQ(result->model.version, 3);
}

TEST_F(PipelineTest, LoadModelAllWithCustomDirectiveResolver) {
  write("doc.orchard", "@cherry\nname = \"cherry\";\nversion = 3;");

  source_map map;
  auto parsed = parse_schema(map, "<cherry-schema>", R"(
name: string;
version: int;
)");
  ASSERT_TRUE(parsed.has_value()) << render_all(parsed.error(), map);

  std::string seen_tag;
  auto result = load_model_all<orchard::dot::test::all_model>(
      map, dir / "doc.orchard",
      [&](std::string_view tag, const file_path &) -> std::optional<schema> {
        seen_tag = std::string(tag);
        if (tag == "cherry")
          return *parsed;

        return std::nullopt;
      });
  ASSERT_TRUE(result.has_value()) << render_all(result.error(), map);
  EXPECT_EQ(seen_tag, "cherry");
  EXPECT_EQ(result->model.name, "cherry");
  EXPECT_EQ(result->model.version, 3);
}

TEST_F(PipelineTest, ContentsReadsInSortedOrder) {
  write("doc.schema.orchard", R"(
alpha: string?;

middle: string?;

zebra: string?;
)");
  write("doc.orchard", "zebra = \"z\";\nmiddle = \"m\";\nalpha = \"a\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);

  EXPECT_EQ(doc->contents.size(), 3u);
  EXPECT_FALSE(doc->contents.empty());
  EXPECT_EQ(doc->contents[0].key, "alpha");
  EXPECT_EQ(doc->contents[1].key, "middle");
  EXPECT_EQ(doc->contents[2].key, "zebra");

  std::vector<std::string> order;
  for (const auto &field : doc->contents)
    order.push_back(field.key);
  EXPECT_EQ(order, (std::vector<std::string>{"alpha", "middle", "zebra"}));

  ASSERT_NE(doc->contents.get("zebra"), nullptr);
  EXPECT_EQ(*doc->contents.get("zebra")->as_string(), "z");
  EXPECT_TRUE(doc->contents.contains("middle"));
  EXPECT_FALSE(doc->contents.contains("missing"));
  EXPECT_EQ(doc->contents.get("missing"), nullptr);
}

TEST_F(PipelineTest, ContentsSetAndErasePreserveOrder) {
  source_map map;
  auto doc = load(map, "<inline>", "@no-schema\nb = 2;\na = 1;");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);

  EXPECT_EQ(doc->contents[0].key, "a");
  EXPECT_EQ(doc->contents[1].key, "b");

  doc->contents.set("c", 3);
  EXPECT_EQ(doc->contents.size(), 3u);
  EXPECT_EQ(doc->contents[2].key, "c");

  doc->contents.set("a", 10);
  EXPECT_EQ(doc->contents.size(), 3u);
  ASSERT_NE(doc->contents.get("a"), nullptr);
  EXPECT_EQ(*doc->contents.get("a")->as_int(), 10);

  EXPECT_TRUE(doc->contents.erase("b"));
  EXPECT_EQ(doc->contents.size(), 2u);
  EXPECT_EQ(doc->contents[0].key, "a");
  EXPECT_EQ(doc->contents[1].key, "c");
  EXPECT_FALSE(doc->contents.erase("missing"));

  std::vector<std::string> keys;
  for (auto &field : doc->contents)
    keys.push_back(field.key);
  EXPECT_EQ(keys, (std::vector<std::string>{"a", "c"}));
}

TEST_F(PipelineTest, ContentsTreatsNonTableRootAsEmpty) {
  contents empty;
  EXPECT_TRUE(empty.empty());
  EXPECT_EQ(empty.size(), 0u);
  EXPECT_EQ(empty.get("a"), nullptr);
  EXPECT_FALSE(empty.contains("a"));
  EXPECT_TRUE(empty.begin() == empty.end());

  contents scalar{value{1}};
  EXPECT_TRUE(scalar.empty());
  EXPECT_EQ(scalar.get("a"), nullptr);
  EXPECT_FALSE(scalar.erase("a"));

  // set() on a non-table root resets to an empty table first.
  scalar.set("b", 2);
  scalar.set("a", 1);
  EXPECT_EQ(scalar.size(), 2u);
  EXPECT_EQ(scalar[0].key, "a");
  EXPECT_EQ(scalar[1].key, "b");
}

TEST_F(PipelineTest, ContentsInteropsWithWrite) {
  write("doc.schema.orchard", R"(
name: string;
)");
  write("doc.orchard", "name = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);

  auto text = ::orchard::dot::write(doc->contents);
  ASSERT_TRUE(text.has_value()) << render(text.error(), map);
  EXPECT_NE(text->find("name = \"x\";"), std::string::npos);
}

} // namespace
