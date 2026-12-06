#include <gtest/gtest.h>

#include <fixtures.hpp>
#include <orchard/dot.hpp>
#include <string>

using namespace orchard::dot;

TEST(SchemaTest, ParsesFieldsAndNestedTables) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
name: string;

opt: int? {
  min = 0;
  max = 3;
  default = 2;
}

features: list? {
  of = "string";
}

target: table? {
  cpu: string;
}
)");

  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  EXPECT_EQ(s->fields().size(), 4u);

  const auto *name = s->find("name");
  ASSERT_NE(name, nullptr);
  EXPECT_EQ(name->type, schema_type::string);
  EXPECT_TRUE(name->required);

  const auto *opt = s->find("opt");
  ASSERT_NE(opt, nullptr);
  EXPECT_EQ(opt->type, schema_type::integer);
  EXPECT_FALSE(opt->required);
  ASSERT_TRUE(opt->min.has_value());
  ASSERT_TRUE(opt->max.has_value());
  ASSERT_TRUE(opt->default_value.has_value());
  EXPECT_EQ(*opt->default_value->as_int(), 2);

  const auto *features = s->find("features");
  ASSERT_NE(features, nullptr);
  ASSERT_TRUE(features->element_type.has_value());
  EXPECT_EQ(*features->element_type, schema_type::string);

  const auto *target = s->find("target");
  ASSERT_NE(target, nullptr);
  EXPECT_EQ(target->type, schema_type::table);
  EXPECT_NE(find_field(target->fields, "cpu"), nullptr);
}

TEST(SchemaTest, MarksBareFieldsRequiredAndQuestionOptional) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
name: string;
nick: string?;
)");

  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  const auto *name = s->find("name");
  ASSERT_NE(name, nullptr);
  EXPECT_TRUE(name->required);

  const auto *nick = s->find("nick");
  ASSERT_NE(nick, nullptr);
  EXPECT_FALSE(nick->required);
}

TEST(SchemaTest, AllowsSchemaWithOnlyAllowUnknown) {
  source_map map;
  auto s = parse_schema(map, "<schema>", "allow_unknown = true;");

  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  EXPECT_TRUE(s->fields().empty());
  EXPECT_TRUE(s->allow_unknown());
}

TEST(SchemaTest, RejectsUnknownType) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(name: wat;)");

  ASSERT_FALSE(s.has_value());
  EXPECT_NE(s.error().front().message.find("unknown type"),
            std::string::npos);
}

TEST(SchemaTest, RejectsUnknownSchemaKey) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
name: string {
  option = true;
}
)");

  ASSERT_FALSE(s.has_value());
  EXPECT_NE(s.error().front().message.find("unknown key"), std::string::npos);
}

TEST(SchemaTest, RejectsLegacyTypeKey) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
name: string {
  type = "string";
}
)");

  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("'type'"), std::string::npos);
}

TEST(SchemaTest, RejectsLegacyRequiredKey) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
name: string? {
  required = true;
}
)");

  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("'required'"), std::string::npos);
}

TEST(SchemaTest, RejectsLegacyFieldsBlock) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
target: table? {
  fields {
    cpu: string;
  }
}
)");

  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().front().code, diag_code::unexpected_token);
}

TEST(SchemaTest, RejectsFieldsWrapper) {
  source_map map;
  auto s = parse_schema(map, "<schema>", "fields { name: string; }");

  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("removed in 2.0.0"),
            std::string::npos);
}

TEST(SchemaTest, RejectsDuplicateField) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
name: string;
name: int?;
)");

  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().front().code, diag_code::duplicate_key);
}

TEST(SchemaTest, RejectsDeclMissingTerminator) {
  source_map map;
  auto s = parse_schema(map, "<schema>", "name: string");

  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().front().code, diag_code::unexpected_token);
}

TEST(SchemaTest, RejectsBadDefaultType) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
opt: int? {
  default = "two";
}
)");

  ASSERT_FALSE(s.has_value());
  EXPECT_NE(s.error().front().message.find("default"), std::string::npos);
}

TEST(SchemaTest, ParsesListOfTables) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
items: list? {
  of = "table";
  allow_unknown = false;

  name: string;
}
)");

  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  const auto *items = s->find("items");
  ASSERT_NE(items, nullptr);
  EXPECT_EQ(items->type, schema_type::list);
  ASSERT_TRUE(items->element_type.has_value());
  EXPECT_EQ(*items->element_type, schema_type::table);
  ASSERT_EQ(items->fields.size(), 1u);
  EXPECT_NE(find_field(items->fields, "name"), nullptr);
}

TEST(SchemaTest, RejectsListOfTablesWithoutFields) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
items: list {
  of = "table";
}
)");

  ASSERT_FALSE(s.has_value());
  EXPECT_NE(s.error().front().message.find("require nested fields"),
            std::string::npos);
}

TEST(SchemaTest, RejectsTableWithoutFields) {
  source_map map;
  auto s = parse_schema(map, "<schema>", "target: table;");

  ASSERT_FALSE(s.has_value());
  EXPECT_NE(s.error().front().message.find("require nested fields"),
            std::string::npos);
}

TEST(SchemaTest, LoadsSchemaFromFixture) {
  source_map map;
  auto s = load_schema(map, test::fixture_path("schema/project.schema.orchard"));

  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  const auto *name = s->find("name");
  ASSERT_NE(name, nullptr);
  EXPECT_EQ(name->type, schema_type::string);
  EXPECT_TRUE(name->required);

  const auto *count = s->find("count");
  ASSERT_NE(count, nullptr);
  ASSERT_TRUE(count->default_value.has_value());
  EXPECT_EQ(*count->default_value->as_int(), 1);
}

TEST(SchemaTest, ParsesStringAndListConstraints) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
name: string? {
  min_length = 2;
  max_length = 8;
}

tags: list? {
  of = "string";
  min_items = 1;
  max_items = 3;
  unique = true;
}
)");

  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  const auto *name = s->find("name");
  ASSERT_NE(name, nullptr);
  ASSERT_TRUE(name->min_length.has_value());
  ASSERT_TRUE(name->max_length.has_value());
  EXPECT_EQ(*name->min_length, 2);
  EXPECT_EQ(*name->max_length, 8);

  const auto *tags = s->find("tags");
  ASSERT_NE(tags, nullptr);
  ASSERT_TRUE(tags->min_items.has_value());
  ASSERT_TRUE(tags->max_items.has_value());
  EXPECT_EQ(*tags->min_items, 1);
  EXPECT_EQ(*tags->max_items, 3);
  EXPECT_TRUE(tags->unique);
}

TEST(SchemaTest, RejectsConstraintsOnWrongTypes) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
name: string? {
  min_items = 1;
  unique = true;
}

tags: list? {
  of = "string";
  min_length = 1;
}
)");

  ASSERT_FALSE(s.has_value());
  ASSERT_GE(s.error().size(), 3u);
}

TEST(SchemaTest, RejectsNegativeAndInvertedConstraints) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
name: string? {
  min_length = 5;
  max_length = 2;
}

tags: list? {
  of = "string";
  min_items = -1;
  max_items = 0;
}
)");

  ASSERT_FALSE(s.has_value());
  ASSERT_GE(s.error().size(), 2u);
}

TEST(SchemaTest, RejectsDefaultViolatingConstraints) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
name: string? {
  min_length = 3;
  default = "ab";
}
)");

  ASSERT_FALSE(s.has_value());
  EXPECT_NE(s.error().front().message.find("default"), std::string::npos);
}

TEST(SchemaTest, ParsesNumberAndAnyTypes) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
count: number? {
  min = 0;
  max = 10.5;
}

payload: any?;
)");

  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  const auto *count = s->find("count");
  ASSERT_NE(count, nullptr);
  EXPECT_EQ(count->type, schema_type::number);
  ASSERT_TRUE(count->min.has_value());
  ASSERT_TRUE(count->max.has_value());

  const auto *payload = s->find("payload");
  ASSERT_NE(payload, nullptr);
  EXPECT_EQ(payload->type, schema_type::any);
}

TEST(SchemaTest, RejectsInvalidNumberDefault) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
count: number? {
  default = "many";
}
)");

  ASSERT_FALSE(s.has_value());
  EXPECT_NE(s.error().front().message.find("default"), std::string::npos);
}

TEST(SchemaTest, RejectsDocumentDirectives) {
  for (const char *directive :
       {"@no-schema\n", "@schema \"s.orchard\"\n", "@cherry\n"}) {
    source_map map;
    auto s = parse_schema(map, "<schema>",
                          std::string(directive) + "name: string;");
    ASSERT_FALSE(s.has_value()) << directive;
    ASSERT_FALSE(s.error().empty());
    EXPECT_EQ(s.error().front().code, diag_code::directive_in_schema)
        << directive;
  }
}

TEST(SchemaTest, ParsesPubMarkers) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
pub name: string;
count: int?;
)");

  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  EXPECT_NE(s->find("name"), nullptr);
  EXPECT_NE(s->find("count"), nullptr);
}

TEST(SchemaTest, AllowsFieldNamedPub) {
  source_map map;
  auto s = parse_schema(map, "<schema>", "pub: string;\n");

  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  EXPECT_NE(s->find("pub"), nullptr);
}

TEST(SchemaTest, RejectsNestedPub) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
target: table {
  pub cpu: string;
}
)");

  ASSERT_FALSE(s.has_value());
  ASSERT_FALSE(s.error().empty());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("top-level"), std::string::npos);
}

TEST(SchemaTest, RejectsMalformedImport) {
  for (const char *text : {"@import 123;\n", "@import { a } \"p\";\n",
                           "@import;\n", "@import { } from \"p\";\n"}) {
    source_map map;
    auto s = parse_schema(map, "<schema>", text);
    ASSERT_FALSE(s.has_value()) << text;
    EXPECT_EQ(s.error().front().code, diag_code::invalid_schema) << text;
  }
}

TEST(SchemaTest, ImportMayFollowFields) {
  source_map map;
  auto s = parse_schema(map, "<schema>",
                        "name: string;\n@import \"nope.schema.orchard\";\n");

  // Parsing accepts a trailing import; resolution fails on the missing file.
  ASSERT_FALSE(s.has_value());
  ASSERT_FALSE(s.error().empty());
}
