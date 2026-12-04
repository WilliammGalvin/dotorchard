#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <orchard/dot.hpp>
#include <string>
#include <utility>
#include <vector>

namespace orchard::dot::test {

struct target_cfg {
  std::string cpu;
  std::vector<std::string> flags;
};

struct config {
  std::string name;
  std::int64_t version{};
  bool pure{};
  double ratio{};
  std::vector<std::string> features;
  target_cfg target;
  std::optional<std::string> note;
};

convert_result<target_cfg> from_value(tag<target_cfg>, const value &v) {
  table_reader reader(v);
  target_cfg cfg;
  reader.required("cpu", cfg.cpu).optional("flags", cfg.flags);
  return reader.finish(std::move(cfg));
}

convert_result<config> from_value(tag<config>, const value &v) {
  table_reader reader(v);
  config cfg;
  reader.required("name", cfg.name)
      .required("version", cfg.version)
      .required("pure", cfg.pure)
      .required("ratio", cfg.ratio)
      .required("features", cfg.features)
      .required("target", cfg.target)
      .optional("note", cfg.note);
  return reader.finish(std::move(cfg));
}

} // namespace orchard::dot::test

namespace {

using namespace orchard::dot;
using orchard::dot::test::config;
using orchard::dot::test::target_cfg;

TEST(ConvertTest, ParsesNestedStruct) {
  source_map map;
  auto doc = parse_string(map, "<test>", R"(
name = "cherry";
version = 3;
pure = true;
ratio = 0.5;
features = ["simd", "lto"];
target {
  cpu = "znver4";
  flags = ["-O2", "-fno-exceptions"];
}
)");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  auto cfg = from_value<config>(*doc);
  ASSERT_TRUE(cfg.has_value()) << render(cfg.error(), map);

  EXPECT_EQ(cfg->name, "cherry");
  EXPECT_EQ(cfg->version, 3);
  EXPECT_TRUE(cfg->pure);
  EXPECT_DOUBLE_EQ(cfg->ratio, 0.5);
  EXPECT_EQ(cfg->features, (std::vector<std::string>{"simd", "lto"}));
  EXPECT_EQ(cfg->target.cpu, "znver4");
  EXPECT_EQ(cfg->target.flags,
            (std::vector<std::string>{"-O2", "-fno-exceptions"}));
  EXPECT_FALSE(cfg->note.has_value());
}

TEST(ConvertTest, ReportsMissingRequiredKey) {
  source_map map;
  auto doc = parse_string(map, "<test>", "flags = [\"a\"];");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  auto cfg = from_value<target_cfg>(*doc);
  ASSERT_FALSE(cfg.has_value());
  EXPECT_EQ(cfg.error().code, diag_code::missing_key);
  EXPECT_NE(cfg.error().message.find("cpu"), std::string::npos);
}

TEST(ConvertTest, ReportsUnknownKey) {
  source_map map;
  auto doc = parse_string(map, "<test>", "cpu = \"x\"; extra = 1;");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  auto cfg = from_value<target_cfg>(*doc);
  ASSERT_FALSE(cfg.has_value());
  EXPECT_EQ(cfg.error().code, diag_code::unknown_key);
  EXPECT_NE(cfg.error().message.find("extra"), std::string::npos);
}

TEST(ConvertTest, AllowUnknownSkipsUnknownKeyCheck) {
  source_map map;
  auto doc = parse_string(map, "<test>", "cpu = \"x\"; extra = 1;");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  table_reader reader(*doc);
  target_cfg cfg;
  reader.required("cpu", cfg.cpu).optional("flags", cfg.flags);
  reader.allow_unknown();

  auto result = reader.finish(std::move(cfg));
  ASSERT_TRUE(result.has_value()) << render(result.error(), map);
  EXPECT_EQ(result->cpu, "x");
}

TEST(ConvertTest, ReportsTypeMismatch) {
  source_map map;
  auto doc = parse_string(map, "<test>", "cpu = 1;");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  auto cfg = from_value<target_cfg>(*doc);
  ASSERT_FALSE(cfg.has_value());
  EXPECT_EQ(cfg.error().code, diag_code::type_mismatch);
}

TEST(ConvertTest, ReportsNonTableValue) {
  source_map map;
  auto doc = parse_string(map, "<test>", "value = 1;");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  const value *scalar = doc->as_table()->get("value");
  ASSERT_NE(scalar, nullptr);

  table_reader reader(*scalar);
  target_cfg cfg;
  reader.required("cpu", cfg.cpu);

  auto result = reader.finish(std::move(cfg));
  ASSERT_FALSE(result.has_value());
  EXPECT_EQ(result.error().code, diag_code::type_mismatch);
}

TEST(ConvertTest, OptionalMissingClearsValue) {
  source_map map;
  auto doc = parse_string(map, "<test>", "a = 1;");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  table_reader reader(*doc);
  reader.allow_unknown();
  int a = 0;
  std::optional<std::string> note = "old";
  reader.required("a", a).optional("note", note);

  auto result = reader.finish(std::move(a));
  ASSERT_TRUE(result.has_value()) << render(result.error(), map);
  EXPECT_EQ(*result, 1);
  EXPECT_FALSE(note.has_value());
}

TEST(ConvertTest, TableBuilderConvertsContainers) {
  table_builder builder;
  builder.set("cpu", std::string("x"));
  builder.set("flags", std::vector<std::string>{"a", "b"});

  auto cfg = from_value<target_cfg>(builder.build());
  ASSERT_TRUE(cfg.has_value()) << render(cfg.error(), source_map{});
  EXPECT_EQ(cfg->cpu, "x");
  EXPECT_EQ(cfg->flags, (std::vector<std::string>{"a", "b"}));
}

TEST(ConvertTest, FinishAllCollectsMultipleErrors) {
  source_map map;
  auto doc = parse_string(map, "<test>", R"(cpu = 1; extra = 2;)");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  table_reader reader(*doc);
  target_cfg cfg;
  reader.required("cpu", cfg.cpu).optional("flags", cfg.flags);

  auto result = reader.finish_all(std::move(cfg));
  ASSERT_FALSE(result.has_value());
  ASSERT_EQ(result.error().size(), 2u);
  EXPECT_EQ(result.error()[0].code, diag_code::type_mismatch);
  EXPECT_EQ(result.error()[1].code, diag_code::unknown_key);
}

TEST(ConvertTest, FinishAllCollectsMissingAndUnknownKeys) {
  source_map map;
  auto doc = parse_string(map, "<test>", R"(extra = 2;)");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  table_reader reader(*doc);
  target_cfg cfg;
  reader.required("cpu", cfg.cpu).required("flags", cfg.flags);

  auto result = reader.finish_all(std::move(cfg));
  ASSERT_FALSE(result.has_value());
  ASSERT_EQ(result.error().size(), 3u);
  EXPECT_EQ(result.error()[0].code, diag_code::missing_key);
  EXPECT_EQ(result.error()[1].code, diag_code::missing_key);
  EXPECT_EQ(result.error()[2].code, diag_code::unknown_key);
}

TEST(ConvertTest, FromValueConvertsParsedText) {
  source_map map;
  auto doc = parse_string(map, "<test>", "cpu = \"x\";");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  auto cfg = from_value<target_cfg>(*doc);
  ASSERT_TRUE(cfg.has_value()) << render(cfg.error(), map);
  EXPECT_EQ(cfg->cpu, "x");
  EXPECT_TRUE(cfg->flags.empty());
}

TEST(ConvertTest, FromValueConvertsLoadedFile) {
  const auto path = std::filesystem::temp_directory_path() /
                    "orchard_convert_from_value_test.orchard";
  {
    std::ofstream out(path, std::ios::binary);
    ASSERT_TRUE(out.is_open());
    out << "cpu = \"znver4\";\nflags = [\"-O2\"];\n";
  }

  source_map map;
  auto doc = load_path(map, path);
  std::filesystem::remove(path);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  auto cfg = from_value<target_cfg>(*doc);
  ASSERT_TRUE(cfg.has_value()) << render(cfg.error(), map);
  EXPECT_EQ(cfg->cpu, "znver4");
  EXPECT_EQ(cfg->flags, (std::vector<std::string>{"-O2"}));
}

} // namespace
