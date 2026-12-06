#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <orchard/dot.hpp>
#include <orchard/dot/schema/schema.hpp>
#include <string>
#include <string_view>

namespace {

using namespace orchard::dot;

class DirectiveLoadTest : public ::testing::Test {
protected:
  std::filesystem::path dir;

  void SetUp() override {
    dir = std::filesystem::temp_directory_path() / "orchard_directive_load_test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
  }

  void TearDown() override { std::filesystem::remove_all(dir); }

  void write(const std::string &name, const std::string &text) {
    std::ofstream out(dir / name, std::ios::binary);
    ASSERT_TRUE(out.is_open());
    out << text;
  }

  void write_at(const std::filesystem::path &path, const std::string &text) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    ASSERT_TRUE(out.is_open());
    out << text;
  }
};

constexpr const char *kSchema = R"(
fields {
  name: string;

  level: int? {
    default = 2;
  }
}
)";

TEST_F(DirectiveLoadTest, SiblingSchemaIsFound) {
  write("doc.schema.orchard", kSchema);
  write("doc.orchard", "name = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);

  const auto *name = doc->contents.get("name");
  ASSERT_NE(name, nullptr);
  EXPECT_EQ(*name->as_string(), "x");

  // Embedded defaults are applied like a separate schema file.
  const auto *level = doc->contents.get("level");
  ASSERT_NE(level, nullptr);
  ASSERT_NE(level->as_int(), nullptr);
  EXPECT_EQ(*level->as_int(), 2);
}

TEST_F(DirectiveLoadTest, SiblingSchemaValidates) {
  write("doc.schema.orchard", kSchema);
  write("doc.orchard", "name = 1;");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_FALSE(doc.has_value());
  ASSERT_FALSE(doc.error().empty());
  EXPECT_EQ(doc.error().front().code, diag_code::type_mismatch);
}

TEST_F(DirectiveLoadTest, MissingSiblingFailsClosed) {
  write("doc.orchard", "name = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_FALSE(doc.has_value());
  ASSERT_FALSE(doc.error().empty());
  EXPECT_EQ(doc.error().front().code, diag_code::missing_schema);
}

TEST_F(DirectiveLoadTest, SchemaDirectiveResolvesRelativeToDocument) {
  write_at(dir / "sub" / "s.orchard", kSchema);
  write("doc.orchard", "@schema \"sub/s.orchard\"\nname = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);
  EXPECT_EQ(*doc->contents.get("name")->as_string(), "x");
}

TEST_F(DirectiveLoadTest, SchemaDirectiveAcceptsAbsolutePath) {
  write("s.orchard", kSchema);
  const std::string directive =
      "@schema \"" + (dir / "s.orchard").string() + "\"\nname = \"x\";";
  write("doc.orchard", directive);

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);
}

TEST_F(DirectiveLoadTest, SchemaDirectiveBeatsSibling) {
  // The sibling would reject the document; the directive schema accepts it.
  write("doc.schema.orchard", "fields {\n  other: string;\n}\n");
  write("other.orchard", kSchema);
  write("doc.orchard", "@schema \"other.orchard\"\nname = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);
  EXPECT_TRUE(doc->warnings.empty());
}

TEST_F(DirectiveLoadTest, RedundantSchemaDirectiveWarns) {
  // The directive names the sibling the loader would find on its own.
  write("doc.schema.orchard", kSchema);
  write("doc.orchard", "@schema \"doc.schema.orchard\"\nname = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);
  EXPECT_EQ(*doc->contents.get("name")->as_string(), "x");

  ASSERT_EQ(doc->warnings.size(), 1u);
  EXPECT_EQ(doc->warnings[0].level, severity::warning);
  EXPECT_EQ(doc->warnings[0].code, diag_code::redundant_directive);
  EXPECT_FALSE(has_errors(doc->warnings));
}

TEST_F(DirectiveLoadTest, NonSiblingSchemaDirectiveIsQuiet) {
  write("doc.schema.orchard", "fields {\n  other: string;\n}\n");
  write("other.orchard", kSchema);
  write("doc.orchard", "@schema \"other.orchard\"\nname = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);
  EXPECT_TRUE(doc->warnings.empty());
}

TEST_F(DirectiveLoadTest, UnresolvableSchemaPathFails) {
  write("doc.orchard", "@schema \"does-not-exist.orchard\"\nname = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_FALSE(doc.has_value());
  ASSERT_FALSE(doc.error().empty());
  EXPECT_EQ(doc.error().front().code, diag_code::io_failure);
}

TEST_F(DirectiveLoadTest, NoSchemaSkipsValidation) {
  write("doc.orchard", "@no-schema\nname = 1;\nextra = [true];");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);
  EXPECT_EQ(*doc->contents.get("name")->as_int(), 1);
}

TEST_F(DirectiveLoadTest, NoSchemaIgnoresSibling) {
  write("doc.schema.orchard", "fields {\n  other: string;\n}\n");
  write("doc.orchard", "@no-schema\nname = 1;");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);
}

TEST_F(DirectiveLoadTest, ContainedValidatesAndStripsSchemaBlock) {
  write("doc.orchard", R"(@contained
schema {
  fields {
    name: string;

    level: int? {
      default = 2;
    }
  }
}
name = "x";
)");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);

  EXPECT_EQ(doc->contents.size(), 2u);
  EXPECT_EQ(*doc->contents.get("name")->as_string(), "x");
  // The schema block is stripped before validation, not an unknown key.
  EXPECT_EQ(doc->contents.get("schema"), nullptr);
  // Embedded defaults are applied.
  ASSERT_NE(doc->contents.get("level"), nullptr);
  EXPECT_EQ(*doc->contents.get("level")->as_int(), 2);
}

TEST_F(DirectiveLoadTest, ContainedValidatesRestOfDocument) {
  write("doc.orchard", R"(@contained
schema {
  fields {
    name: string;
  }
}
name = 1;
extra = 2;
)");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_FALSE(doc.has_value());
  ASSERT_EQ(doc.error().size(), 2u);
  EXPECT_EQ(doc.error()[0].code, diag_code::type_mismatch);
  EXPECT_EQ(doc.error()[1].code, diag_code::unknown_key);
}

TEST_F(DirectiveLoadTest, ContainedMissingBlockFails) {
  write("doc.orchard", "@contained\nname = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_FALSE(doc.has_value());
  ASSERT_FALSE(doc.error().empty());
  EXPECT_EQ(doc.error().front().code, diag_code::missing_schema);
}

TEST_F(DirectiveLoadTest, ContainedRejectsInvalidEmbeddedSchema) {
  write("doc.orchard", R"(@contained
schema {
  fields {
    name: wat;
  }
}
name = "x";
)");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_FALSE(doc.has_value());
  ASSERT_FALSE(doc.error().empty());
  EXPECT_EQ(doc.error().front().code, diag_code::invalid_schema);
}

TEST_F(DirectiveLoadTest, SchemaFileWithDirectiveIsRejected) {
  write("s.orchard", "@no-schema\nfields {\n  name: string;\n}\n");
  write("doc.orchard", "@schema \"s.orchard\"\nname = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_FALSE(doc.has_value());
  ASSERT_FALSE(doc.error().empty());
}

TEST_F(DirectiveLoadTest, StringLoadWithNoSchemaDirective) {
  source_map map;
  auto doc = load(map, "<inline>", "@no-schema\nname = 1;");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);
  EXPECT_EQ(*doc->contents.get("name")->as_int(), 1);
}

TEST_F(DirectiveLoadTest, StringLoadWithoutDirectiveFails) {
  source_map map;
  auto doc = load(map, "<inline>", "name = \"x\";");
  ASSERT_FALSE(doc.has_value());
  ASSERT_FALSE(doc.error().empty());
  EXPECT_EQ(doc.error().front().code, diag_code::missing_schema);
}

TEST_F(DirectiveLoadTest, StringLoadSchemaDirectiveResolvesAgainstCwd) {
  write("s.orchard", kSchema);
  const std::string text =
      "@schema \"" + (dir / "s.orchard").string() + "\"\nname = \"x\";";

  source_map map;
  auto doc = load(map, "<inline>", text);
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);
  EXPECT_EQ(*doc->contents.get("name")->as_string(), "x");
}

TEST_F(DirectiveLoadTest, StringLoadContained) {
  source_map map;
  auto doc = load(map, "<inline>", R"(@contained
schema {
  fields {
    name: string;
  }
}
name = "x";
)");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);
  EXPECT_EQ(doc->contents.size(), 1u);
  EXPECT_EQ(*doc->contents.get("name")->as_string(), "x");
}

TEST_F(DirectiveLoadTest, CustomDirectiveNeedsHostResolver) {
  write("doc.orchard", "@cherry\nname = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_FALSE(doc.has_value());
  ASSERT_FALSE(doc.error().empty());
  EXPECT_EQ(doc.error().front().code, diag_code::unresolved_directive);
}

TEST_F(DirectiveLoadTest, CustomDirectiveResolvesThroughHost) {
  write("doc.orchard", "@cherry\nname = \"x\";");

  source_map map;
  auto parsed = parse_schema(map, "<cherry-schema>", kSchema);
  ASSERT_TRUE(parsed.has_value()) << render_all(parsed.error(), map);

  std::string seen_tag;
  file_path seen_document;
  auto doc = load(map, dir / "doc.orchard",
                  [&](std::string_view tag, const file_path &document)
                      -> std::optional<schema> {
                    seen_tag = std::string(tag);
                    seen_document = document;
                    if (tag != "cherry")
                      return std::nullopt;

                    return *parsed;
                  });
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);

  EXPECT_EQ(seen_tag, "cherry");
  EXPECT_EQ(seen_document, dir / "doc.orchard");
  EXPECT_EQ(*doc->contents.get("name")->as_string(), "x");
  ASSERT_NE(doc->contents.get("level"), nullptr);
  EXPECT_EQ(*doc->contents.get("level")->as_int(), 2);
}

TEST_F(DirectiveLoadTest, CustomDirectiveDeclinedByHostFails) {
  write("doc.orchard", "@cherry\nname = \"x\";");

  source_map map;
  auto doc = load(
      map, dir / "doc.orchard",
      [](std::string_view, const file_path &) -> std::optional<schema> {
        return std::nullopt;
      });
  ASSERT_FALSE(doc.has_value());
  ASSERT_FALSE(doc.error().empty());
  EXPECT_EQ(doc.error().front().code, diag_code::unresolved_directive);
}

TEST_F(DirectiveLoadTest, CustomDirectiveDoesNotFallBackToSibling) {
  write("doc.schema.orchard", kSchema);
  write("doc.orchard", "@cherry\nname = 1;");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_FALSE(doc.has_value());
  ASSERT_FALSE(doc.error().empty());
  EXPECT_EQ(doc.error().front().code, diag_code::unresolved_directive);
}

TEST_F(DirectiveLoadTest, StringLoadCustomDirectiveResolvesThroughHost) {
  source_map map;
  auto parsed = parse_schema(map, "<cherry-schema>", kSchema);
  ASSERT_TRUE(parsed.has_value()) << render_all(parsed.error(), map);

  auto doc = load(map, "<inline>", "@cherry\nname = \"x\";",
                  [&](std::string_view tag, const file_path &document)
                      -> std::optional<schema> {
                    EXPECT_EQ(tag, "cherry");
                    EXPECT_TRUE(document.empty());
                    return *parsed;
                  });
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);
  EXPECT_EQ(*doc->contents.get("name")->as_string(), "x");
  EXPECT_EQ(*doc->contents.get("level")->as_int(), 2);
}

TEST_F(DirectiveLoadTest, CustomDirectiveEmptyResolverFailsClosed) {
  write("doc.orchard", "@cherry\nname = \"x\";");

  source_map map;
  custom_directive_resolver empty;
  auto doc = load(map, dir / "doc.orchard", empty);
  ASSERT_FALSE(doc.has_value());
  ASSERT_FALSE(doc.error().empty());
  EXPECT_EQ(doc.error().front().code, diag_code::unresolved_directive);
}

TEST_F(DirectiveLoadTest, CustomDirectiveHostErrorPropagates) {
  write("doc.orchard", "@cherry\nname = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard",
                  [](std::string_view tag, const file_path &)
                      -> std::expected<std::optional<schema>, diagnostics> {
                    return std::unexpected(diagnostics{make_error(
                        diag_code::unknown_key, no_span,
                        "host declined tag '" + std::string(tag) +
                            "': not registered")});
                  });
  ASSERT_FALSE(doc.has_value());
  ASSERT_EQ(doc.error().size(), 1u);
  EXPECT_EQ(doc.error().front().code, diag_code::unknown_key);
  EXPECT_NE(doc.error().front().message.find("not registered"),
            std::string::npos);
}

TEST_F(DirectiveLoadTest, BomPrefixedFileLoadsWithDirective) {
  write("doc.schema.orchard", kSchema);
  write("doc.orchard",
        "\xEF\xBB\xBF@schema \"doc.schema.orchard\"\nname = \"x\";");

  source_map map;
  auto doc = load(map, dir / "doc.orchard");
  ASSERT_TRUE(doc.has_value()) << render_all(doc.error(), map);
  EXPECT_EQ(*doc->contents.get("name")->as_string(), "x");
  EXPECT_EQ(doc->directive.kind, schema_directive_kind::schema_path);
  EXPECT_EQ(doc->directive.path, "doc.schema.orchard");
}

TEST_F(DirectiveLoadTest, LoadedDocumentKeepsDirective) {
  write("doc.orchard", "@contained\nschema { fields { name: string; } }\n"
                       "name = \"x\";");

  source_map map;
  auto contained = load(map, dir / "doc.orchard");
  ASSERT_TRUE(contained.has_value()) << render_all(contained.error(), map);
  EXPECT_EQ(contained->directive.kind, schema_directive_kind::contained);

  write("plain.orchard", "name = \"x\";");
  write("plain.schema.orchard", kSchema);
  auto sibling = load(map, dir / "plain.orchard");
  ASSERT_TRUE(sibling.has_value()) << render_all(sibling.error(), map);
  EXPECT_EQ(sibling->directive.kind, schema_directive_kind::none);
}

} // namespace
