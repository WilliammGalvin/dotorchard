#include <gtest/gtest.h>

#include <fixtures.hpp>
#include <orchard/dot.hpp>
#include <string>

using namespace orchard::dot;

TEST(SchemaTest, ParsesFieldsAndNestedTables) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
fields {
  name {
    type = "string";
    required = true;
  }

  opt {
    type = "int";
    min = 0;
    max = 3;
    default = 2;
  }

  features {
    type = "list";
    of = "string";
  }

  target {
    type = "table";
    fields {
      cpu {
        type = "string";
        required = true;
      }
    }
  }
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

TEST(SchemaTest, RequiresFieldsTable) {
  source_map map;
  auto s = parse_schema(map, "<schema>", "allow_unknown = true;");

  ASSERT_FALSE(s.has_value());
  ASSERT_FALSE(s.error().empty());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
}

TEST(SchemaTest, RejectsUnknownType) {
  source_map map;
  auto s = parse_schema(map, "<schema>",
                        R"(fields { name { type = "wat"; } })");

  ASSERT_FALSE(s.has_value());
  EXPECT_NE(s.error().front().message.find("unknown type"),
            std::string::npos);
}

TEST(SchemaTest, RejectsUnknownSchemaKey) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
fields {
  name {
    type = "string";
    option = true;
  }
}
)");

  ASSERT_FALSE(s.has_value());
  EXPECT_NE(s.error().front().message.find("unknown key"), std::string::npos);
}

TEST(SchemaTest, RejectsBadDefaultType) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
fields {
  opt {
    type = "int";
    default = "two";
  }
}
)");

  ASSERT_FALSE(s.has_value());
  EXPECT_NE(s.error().front().message.find("default"), std::string::npos);
}

TEST(SchemaTest, ParsesListOfTables) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
fields {
  items {
    type = "list";
    of = "table";
    allow_unknown = false;
    fields {
      name {
        type = "string";
        required = true;
      }
    }
  }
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
fields {
  items {
    type = "list";
    of = "table";
  }
}
)");

  ASSERT_FALSE(s.has_value());
  EXPECT_NE(s.error().front().message.find("require 'fields'"),
            std::string::npos);
}

TEST(SchemaTest, RejectsTableWithoutFields) {
  source_map map;
  auto s = parse_schema(map, "<schema>",
                        R"(fields { target { type = "table"; } })");

  ASSERT_FALSE(s.has_value());
  EXPECT_NE(s.error().front().message.find("require 'fields'"),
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
