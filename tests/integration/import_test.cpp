#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <orchard/dot.hpp>
#include <orchard/dot/schema/schema.hpp>
#include <string>

namespace {

using namespace orchard::dot;

class ImportTest : public ::testing::Test {
protected:
  std::filesystem::path dir;

  void SetUp() override {
    dir = std::filesystem::temp_directory_path() / "orchard_import_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
  }

  void TearDown() override { std::filesystem::remove_all(dir); }

  void write(const std::string &name, const std::string &text) {
    write_at(dir / name, text);
  }

  void write_at(const std::filesystem::path &path, const std::string &text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    ASSERT_TRUE(out.is_open());
    out << text;
  }
};

constexpr const char *kCommon = R"(pub address: table {
  street: string;
  city: string;
}

pub retries: int? {
  default = 3;
}

internal_note: string?;
)";

TEST_F(ImportTest, FullImportMergesPublicFields) {
  write("common.schema.orchard", kCommon);
  write("main.schema.orchard",
        "@import \"common.schema.orchard\";\nname: string;\n");

  source_map map;
  auto s = load_schema(map, dir / "main.schema.orchard");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  EXPECT_NE(s->find("name"), nullptr);
  EXPECT_NE(s->find("address"), nullptr);
  EXPECT_NE(s->find("retries"), nullptr);
  EXPECT_EQ(s->find("internal_note"), nullptr);
}

TEST_F(ImportTest, SelectiveImportTakesOnlyNamedFields) {
  write("common.schema.orchard", kCommon);
  write("main.schema.orchard",
        "@import { address } from \"common.schema.orchard\";\n"
        "name: string;\n");

  source_map map;
  auto s = load_schema(map, dir / "main.schema.orchard");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  EXPECT_NE(s->find("address"), nullptr);
  EXPECT_EQ(s->find("retries"), nullptr);
}

TEST_F(ImportTest, SelectiveImportOfPrivateFieldFails) {
  write("common.schema.orchard", kCommon);
  write("main.schema.orchard",
        "@import { internal_note } from \"common.schema.orchard\";\n");

  source_map map;
  auto s = load_schema(map, dir / "main.schema.orchard");
  ASSERT_FALSE(s.has_value());
  ASSERT_FALSE(s.error().empty());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("private"), std::string::npos);
}

TEST_F(ImportTest, SelectiveImportOfMissingFieldFails) {
  write("common.schema.orchard", kCommon);
  write("main.schema.orchard",
        "@import { nope } from \"common.schema.orchard\";\n");

  source_map map;
  auto s = load_schema(map, dir / "main.schema.orchard");
  ASSERT_FALSE(s.has_value());
  ASSERT_FALSE(s.error().empty());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("no field"), std::string::npos);
}

TEST_F(ImportTest, EmptyImportListFails) {
  write("common.schema.orchard", kCommon);
  write("main.schema.orchard", "@import {} from \"common.schema.orchard\";\n");

  source_map map;
  auto s = load_schema(map, dir / "main.schema.orchard");
  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
}

TEST_F(ImportTest, ImportCycleFails) {
  write("a.schema.orchard", "@import \"b.schema.orchard\";\na: string;\n");
  write("b.schema.orchard", "@import \"a.schema.orchard\";\nb: string;\n");

  source_map map;
  auto s = load_schema(map, dir / "a.schema.orchard");
  ASSERT_FALSE(s.has_value());
  ASSERT_FALSE(s.error().empty());
  EXPECT_EQ(s.error().front().code, diag_code::import_cycle);
}

TEST_F(ImportTest, SelfImportFails) {
  write("s.schema.orchard", "@import \"s.schema.orchard\";\na: string;\n");

  source_map map;
  auto s = load_schema(map, dir / "s.schema.orchard");
  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().front().code, diag_code::import_cycle);
}

TEST_F(ImportTest, TransitiveImportsResolve) {
  write("c.schema.orchard", "pub x: string;\n");
  write("b.schema.orchard", "@import \"c.schema.orchard\";\npub y: string;\n");
  write("a.schema.orchard", "@import \"b.schema.orchard\";\n");

  source_map map;
  auto s = load_schema(map, dir / "a.schema.orchard");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  EXPECT_NE(s->find("x"), nullptr);
  EXPECT_NE(s->find("y"), nullptr);
}

TEST_F(ImportTest, ConflictWithOwnFieldFails) {
  write("common.schema.orchard", kCommon);
  write("main.schema.orchard",
        "@import \"common.schema.orchard\";\nretries: int;\n");

  source_map map;
  auto s = load_schema(map, dir / "main.schema.orchard");
  ASSERT_FALSE(s.has_value());
  ASSERT_FALSE(s.error().empty());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("already declared"),
            std::string::npos);
}

TEST_F(ImportTest, ConflictBetweenImportsFails) {
  write("one.schema.orchard", "pub shared: string;\n");
  write("two.schema.orchard", "pub shared: int;\n");
  write("main.schema.orchard",
        "@import \"one.schema.orchard\";\n@import \"two.schema.orchard\";\n");

  source_map map;
  auto s = load_schema(map, dir / "main.schema.orchard");
  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
}

TEST_F(ImportTest, ImportResolvesRelativeToImporter) {
  write_at(dir / "sub" / "common.schema.orchard", "pub a: string;\n");
  write("main.schema.orchard", "@import \"sub/common.schema.orchard\";\n");

  source_map map;
  auto s = load_schema(map, dir / "main.schema.orchard");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  EXPECT_NE(s->find("a"), nullptr);
}

TEST_F(ImportTest, NonOrchardImportFails) {
  write("main.schema.orchard", "@import \"notes.txt\";\n");

  source_map map;
  auto s = load_schema(map, dir / "main.schema.orchard");
  ASSERT_FALSE(s.has_value());
  ASSERT_FALSE(s.error().empty());
  EXPECT_NE(s.error().front().message.find("not an Orchard file"),
            std::string::npos);
}

TEST_F(ImportTest, MissingImportFileFails) {
  write("main.schema.orchard", "@import \"nope.schema.orchard\";\n");

  source_map map;
  auto s = load_schema(map, dir / "main.schema.orchard");
  ASSERT_FALSE(s.has_value());
  ASSERT_FALSE(s.error().empty());
}

TEST_F(ImportTest, ImportedDocumentValidates) {
  write("common.schema.orchard", kCommon);
  write("main.schema.orchard",
        "@import \"common.schema.orchard\";\nname: string;\n");
  write("doc.orchard",
        "@schema \"main.schema.orchard\"\n"
        "name = \"x\";\naddress { street = \"s\"; city = \"c\"; }\n");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);
  EXPECT_NE(doc->contents.get("retries"), nullptr);
}

TEST_F(ImportTest, DocumentSideImportIsRejected) {
  write("doc.orchard", "@import \"common.schema.orchard\";\nname = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_FALSE(doc.has_value());
  ASSERT_FALSE(doc.error().empty());
  EXPECT_EQ(doc.error().front().code, diag_code::unresolved_directive);
  EXPECT_NE(doc.error().front().message.find("schema files"),
            std::string::npos);
}

TEST_F(ImportTest, DocumentSideTypeAndEnumAreRejected) {
  for (const char *text : {"@type port int;\nname = \"x\";",
                           "@enum region { us_east };\nname = \"x\";"}) {
    write("doc.orchard", text);

    source_map map;
    auto doc = load(map, dir / "doc.orchard");
    ASSERT_FALSE(doc.has_value()) << text;
    ASSERT_FALSE(doc.error().empty()) << text;
    EXPECT_EQ(doc.error().front().code, diag_code::unresolved_directive)
        << text;
    EXPECT_NE(doc.error().front().message.find("schema files"),
              std::string::npos)
        << text;
  }
}

TEST_F(ImportTest, FullImportBringsPublicAliasesAndEnums) {
  write("common.schema.orchard", R"(
pub @type port int {
  min = 1;
  max = 65535;
}
pub @enum region { us_east, us_west };

@type private_alias int;
)");
  write("main.schema.orchard", R"(
@import "common.schema.orchard";
proxy: port?;
home: region?;
)");

  source_map map;
  auto s = load_schema(map, dir / "main.schema.orchard");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  EXPECT_EQ(s->find("port"), nullptr);
  EXPECT_EQ(s->find("region"), nullptr);

  const auto *proxy = s->find("proxy");
  ASSERT_NE(proxy, nullptr);
  EXPECT_EQ(proxy->type, schema_type::integer);
  ASSERT_TRUE(proxy->max.has_value());
  EXPECT_EQ(*proxy->max->as_int(), 65535);

  const auto *home = s->find("home");
  ASSERT_NE(home, nullptr);
  EXPECT_EQ(home->type, schema_type::string);
  EXPECT_EQ(home->one_of.size(), 2u);
}

TEST_F(ImportTest, SelectiveImportBringsAliasAndEnum) {
  write("common.schema.orchard", R"(
pub @type port int { min = 1; max = 65535; }
pub @enum region { us_east, us_west };
pub name: string;
)");
  write("main.schema.orchard", R"(
@import { port, region } from "common.schema.orchard";
proxy: port?;
home: region?;
)");

  source_map map;
  auto s = load_schema(map, dir / "main.schema.orchard");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  ASSERT_NE(s->find("proxy"), nullptr);
  EXPECT_EQ(s->find("proxy")->type, schema_type::integer);
  ASSERT_NE(s->find("home"), nullptr);
  EXPECT_EQ(s->find("home")->type, schema_type::string);
  EXPECT_EQ(s->find("name"), nullptr);
}

TEST_F(ImportTest, TransitiveImportsBringAliasesAndEnums) {
  write("c.schema.orchard", R"(
pub @type port int { min = 1; max = 65535; }
pub @enum region { us_east, us_west };
)");
  write("b.schema.orchard", R"(
@import "c.schema.orchard";
pub endpoint: table {
  host: string;
  port: port;
}
)");
  write("a.schema.orchard", R"(
@import "b.schema.orchard";
proxy: port?;
home: region?;
)");

  source_map map;
  auto s = load_schema(map, dir / "a.schema.orchard");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  ASSERT_NE(s->find("endpoint"), nullptr);
  ASSERT_NE(s->find("proxy"), nullptr);
  EXPECT_EQ(s->find("proxy")->type, schema_type::integer);
  ASSERT_NE(s->find("home"), nullptr);
  EXPECT_EQ(s->find("home")->type, schema_type::string);

  auto endpoint = parse_string(map, "<doc>",
                               R"(endpoint { host = "db"; port = 5432; })");
  ASSERT_TRUE(endpoint.has_value()) << render(endpoint.error(), map);
  EXPECT_TRUE(validate(*endpoint, *s).empty());
}

TEST_F(ImportTest, ConflictBetweenAliasAndFieldFails) {
  write("common.schema.orchard", "pub @type shared int;\n");
  write("main.schema.orchard",
        "@import \"common.schema.orchard\";\nshared: string;\n");

  source_map map;
  auto s = load_schema(map, dir / "main.schema.orchard");
  ASSERT_FALSE(s.has_value());
  ASSERT_FALSE(s.error().empty());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("already declared"),
            std::string::npos);
  ASSERT_FALSE(s.error().front().notes.empty());
  EXPECT_NE(s.error().front().notes.front().message.find("already declared"),
            std::string::npos);
}

TEST_F(ImportTest, UnknownSelectiveImportMentionsDeclarationKinds) {
  write("common.schema.orchard", "pub name: string;\n");
  write("main.schema.orchard",
        "@import { nope } from \"common.schema.orchard\";\n");

  source_map map;
  auto s = load_schema(map, dir / "main.schema.orchard");
  ASSERT_FALSE(s.has_value());
  ASSERT_FALSE(s.error().empty());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("field, alias, or enum"),
            std::string::npos);
}

TEST_F(ImportTest, SelectiveImportOfPrivateAliasAndEnumFails) {
  write("common.schema.orchard", R"(
@type hidden_port int;
@enum hidden_region { a, b };
)");

  for (const char *name : {"hidden_port", "hidden_region"}) {
    write("main.schema.orchard",
          std::string("@import { ") + name + " } from "
          "\"common.schema.orchard\";\n");

    source_map map;
    auto s = load_schema(map, dir / "main.schema.orchard");
    ASSERT_FALSE(s.has_value()) << name;
    ASSERT_FALSE(s.error().empty()) << name;
    EXPECT_EQ(s.error().front().code, diag_code::invalid_schema) << name;
    EXPECT_NE(s.error().front().message.find("private"), std::string::npos)
        << name;
  }
}

} // namespace
