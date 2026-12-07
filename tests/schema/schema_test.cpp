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
  EXPECT_NE(s.error().front().message.find("no longer supported"),
            std::string::npos);
}

TEST(SchemaTest, RejectsDuplicateField) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
name: string;
name: int?;
)");

  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("already declared"),
            std::string::npos);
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

TEST(SchemaTest, ParsesNumberType) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
count: number? {
  min = 0;
  max = 10.5;
}
)");

  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  const auto *count = s->find("count");
  ASSERT_NE(count, nullptr);
  EXPECT_EQ(count->type, schema_type::number);
  ASSERT_TRUE(count->min.has_value());
  ASSERT_TRUE(count->max.has_value());
}

TEST(SchemaTest, RejectsAnyType) {
  source_map map;
  auto s = parse_schema(map, "<schema>", "payload: any?;\n");

  ASSERT_FALSE(s.has_value());
  ASSERT_FALSE(s.error().empty());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("unknown type"),
            std::string::npos);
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

TEST(SchemaTest, AllowsOpenTableWithoutNestedFields) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
env: table? {
  allow_unknown = true;
}
)");

  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_NE(s->find("env"), nullptr);
  EXPECT_TRUE(s->find("env")->allow_unknown);
}

TEST(SchemaTest, AllowsOpenListOfTablesWithoutNestedFields) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
tags: list? {
  of = "table";
  allow_unknown = true;
}
)");

  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
}

TEST(SchemaTest, ParsesTimestampFields) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
when: timestamp;
stamp: timestamp?;
)");

  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  const auto *when = s->find("when");
  ASSERT_NE(when, nullptr);
  EXPECT_EQ(when->type, schema_type::timestamp);
  EXPECT_TRUE(when->required);

  const auto *stamp = s->find("stamp");
  ASSERT_NE(stamp, nullptr);
  EXPECT_EQ(stamp->type, schema_type::timestamp);
  EXPECT_FALSE(stamp->required);
}

TEST(SchemaTest, AcceptsTimestampDefaultAndLengthLimits) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
when: timestamp? {
  default = "2026-12-06T13:00:00Z";
  min_length = 20;
  max_length = 30;
}
)");

  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  const auto *when = s->find("when");
  ASSERT_NE(when, nullptr);
  ASSERT_TRUE(when->default_value.has_value());
  EXPECT_EQ(*when->default_value->as_string(), "2026-12-06T13:00:00Z");
  ASSERT_TRUE(when->min_length.has_value());
  EXPECT_EQ(*when->min_length, 20);
  ASSERT_TRUE(when->max_length.has_value());
  EXPECT_EQ(*when->max_length, 30);
}

TEST(SchemaTest, RejectsBadTimestampDefault) {
  for (const char *def : {"default = 1;", "default = \"not-a-timestamp\";"}) {
    source_map map;
    auto s = parse_schema(
        map, "<schema>",
        std::string("when: timestamp? {\n  ") + def + "\n}");
    ASSERT_FALSE(s.has_value()) << def;
    EXPECT_EQ(s.error().front().code, diag_code::invalid_schema) << def;
    EXPECT_NE(s.error().front().message.find("default"), std::string::npos)
        << def;
  }
}

TEST(SchemaTest, RejectsMinMaxOnTimestamp) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
when: timestamp? {
  min = 0;
}
)");

  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("'min' and 'max'"),
            std::string::npos);
}

TEST(SchemaTest, AllowsTimestampOneOf) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
when: timestamp? {
  one_of = ["2026-12-06T13:00:00Z", "2026-12-07T13:00:00Z"];
}
)");

  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_NE(s->find("when"), nullptr);
  EXPECT_EQ(s->find("when")->one_of.size(), 2u);
}

TEST(SchemaTest, ParsesAliasesAndEnums) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
pub @type port int {
  min = 1;
  max = 65535;
}

@type backend_port port {
  max = 9000;
}

pub @enum region { us_east, us_west, eu_central };

proxy: port?;
backend: backend_port;
home: region? {
  default = "us_west";
}
)");

  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  EXPECT_EQ(s->find("port"), nullptr);
  EXPECT_EQ(s->find("backend_port"), nullptr);
  EXPECT_EQ(s->find("region"), nullptr);

  const auto *proxy = s->find("proxy");
  ASSERT_NE(proxy, nullptr);
  EXPECT_EQ(proxy->type, schema_type::integer);
  ASSERT_TRUE(proxy->min.has_value());
  ASSERT_TRUE(proxy->max.has_value());
  EXPECT_EQ(*proxy->min->as_int(), 1);
  EXPECT_EQ(*proxy->max->as_int(), 65535);

  const auto *backend = s->find("backend");
  ASSERT_NE(backend, nullptr);
  EXPECT_EQ(backend->type, schema_type::integer);
  ASSERT_TRUE(backend->min.has_value());
  ASSERT_TRUE(backend->max.has_value());
  EXPECT_EQ(*backend->min->as_int(), 1);
  EXPECT_EQ(*backend->max->as_int(), 9000);

  const auto *home = s->find("home");
  ASSERT_NE(home, nullptr);
  EXPECT_EQ(home->type, schema_type::string);
  ASSERT_EQ(home->one_of.size(), 3u);
  ASSERT_TRUE(home->default_value.has_value());
  EXPECT_EQ(*home->default_value->as_string(), "us_west");
}

TEST(SchemaTest, RejectsNestedAliasesEnumsAndPub) {
  for (const char *text : {R"(target: table { @type port int; })",
                           R"(target: table { @enum region { a }; })",
                           R"(target: table { @type port int { fields { a: string; } } })",
                           R"(target: table { pub @type port int; })",
                           R"(target: table { pub @enum region { a }; })"}) {
    source_map map;
    auto s = parse_schema(map, "<schema>", text);
    ASSERT_FALSE(s.has_value()) << text;
    ASSERT_FALSE(s.error().empty()) << text;
    EXPECT_EQ(s.error().front().code, diag_code::invalid_schema) << text;
  }
}

TEST(SchemaTest, RejectsOptionalAliasDeclaration) {
  for (const char *text : {"@type port? int;", "@type port int?;"}) {
    source_map map;
    auto s = parse_schema(map, "<schema>", text);
    ASSERT_FALSE(s.has_value()) << text;
    EXPECT_EQ(s.error().front().code, diag_code::invalid_schema) << text;
    EXPECT_NE(s.error().front().message.find("optional"), std::string::npos)
        << text;
  }
}

TEST(SchemaTest, RejectsEmptyEnum) {
  source_map map;
  auto s = parse_schema(map, "<schema>", "@enum region { };");

  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("at least one member"),
            std::string::npos);
}

TEST(SchemaTest, RejectsBadEnumMembers) {
  for (const char *text : {"@enum region { true };",
                           "@enum region { 1 };",
                           "@enum region { a, false };"}) {
    source_map map;
    auto s = parse_schema(map, "<schema>", text);
    ASSERT_FALSE(s.has_value()) << text;
    EXPECT_EQ(s.error().front().code, diag_code::invalid_schema) << text;
  }
}

TEST(SchemaTest, RejectsBuiltinTypeShadowing) {
  for (const char *text : {"@type string int;", "@type int string;",
                           "@enum bool { a };"}) {
    source_map map;
    auto s = parse_schema(map, "<schema>", text);
    ASSERT_FALSE(s.has_value()) << text;
    EXPECT_EQ(s.error().front().code, diag_code::invalid_schema) << text;
    EXPECT_NE(s.error().front().message.find("builtin"), std::string::npos)
        << text;
  }
}

TEST(SchemaTest, RejectsDuplicateDeclarations) {
  for (const char *text : {
           "@type x int;\n@type x string;\n",
           "@type x int;\n@enum x { a };\n",
           "@type x int;\nx: string;\n",
           "@enum x { a };\nx: string;\n",
       }) {
    source_map map;
    auto s = parse_schema(map, "<schema>", text);
    ASSERT_FALSE(s.has_value()) << text;
    EXPECT_EQ(s.error().front().code, diag_code::invalid_schema) << text;
    EXPECT_NE(s.error().front().message.find("already declared"),
              std::string::npos)
        << text;
  }
}

TEST(SchemaTest, RejectsAliasCyclesIncludingSelf) {
  for (const char *text : {
           "@type a b;\n@type b a;\n",
           "@type self self;\n",
           "@type a b;\n@type b c;\n@type c a;\n",
       }) {
    source_map map;
    auto s = parse_schema(map, "<schema>", text);
    ASSERT_FALSE(s.has_value()) << text;
    ASSERT_FALSE(s.error().empty()) << text;
    EXPECT_EQ(s.error().front().code, diag_code::invalid_schema) << text;
    EXPECT_NE(s.error().front().message.find("cycle"), std::string::npos)
        << text;
  }
}

TEST(SchemaTest, RejectsUnknownAliasBaseType) {
  source_map map;
  auto s = parse_schema(map, "<schema>", "@type port wat;");

  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("unknown type"), std::string::npos);
  EXPECT_NE(s.error().front().message.find("wat"), std::string::npos);
}

TEST(SchemaTest, RejectsEnumWithExplicitOneOf) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
@enum region { us_east, us_west }
home: region {
  one_of = ["us_east"];
}
)");

  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("cannot combine"),
            std::string::npos);
}

TEST(SchemaTest, RejectsPubImport) {
  source_map map;
  auto s = parse_schema(map, "<schema>",
                        "pub @import \"other.schema.orchard\";");

  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("file-local"), std::string::npos);
}

TEST(SchemaTest, RejectsTypeAndEnumDirectivesInDocuments) {
  for (const char *text : {"@type port int;\nname = \"x\";",
                           "@enum region { us_east };\nname = \"x\";"}) {
    source_map map;
    auto doc = parse_string(map, "<doc>", text);
    ASSERT_FALSE(doc.has_value()) << text;
    EXPECT_EQ(doc.error().code, diag_code::unresolved_directive) << text;
    EXPECT_NE(doc.error().message.find("schema files"), std::string::npos)
        << text;
  }
}
