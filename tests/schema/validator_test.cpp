#include <gtest/gtest.h>

#include <fixtures.hpp>
#include <orchard/dot.hpp>
#include <string>

using namespace orchard::dot;

TEST(ValidatorTest, ReportsMissingRequiredKey) {
  source_map map;
  auto s = parse_schema(map, "<schema>",
                        R"(fields { name { type = "string"; required = true; } })");
  auto doc = parse_string(map, "<doc>", "");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  auto errors = validate(*doc, *s);
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors.front().code, diag_code::missing_key);
  EXPECT_NE(errors.front().message.find("name"), std::string::npos);
}

TEST(ValidatorTest, ReportsUnknownKey) {
  source_map map;
  auto s = parse_schema(map, "<schema>",
                        R"(fields { name { type = "string"; } })");
  auto doc = parse_string(map, "<doc>", "name = \"x\"; extra = 1;");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  auto errors = validate(*doc, *s);
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors.front().code, diag_code::unknown_key);
  EXPECT_NE(errors.front().message.find("extra"), std::string::npos);
}

TEST(ValidatorTest, ReportsTypeMismatch) {
  source_map map;
  auto s = parse_schema(map, "<schema>",
                        R"(fields { name { type = "string"; } })");
  auto doc = parse_string(map, "<doc>", "name = 1;");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  auto errors = validate(*doc, *s);
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors.front().code, diag_code::type_mismatch);
}

TEST(ValidatorTest, ReportsIntegerRange) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
fields {
  level {
    type = "int";
    min = 0;
    max = 3;
  }
}
)");
  auto doc = parse_string(map, "<doc>", "level = 4;");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  auto errors = validate(*doc, *s);
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors.front().code, diag_code::out_of_range);
  EXPECT_NE(errors.front().message.find("maximum"), std::string::npos);
}

TEST(ValidatorTest, ReportsOneOfFailure) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
fields {
  mode {
    type = "string";
    one_of = ["debug", "release"];
  }
}
)");
  auto doc = parse_string(map, "<doc>", "mode = \"other\";");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  auto errors = validate(*doc, *s);
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors.front().code, diag_code::not_one_of);
}

TEST(ValidatorTest, ReportsListElementMismatch) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
fields {
  features {
    type = "list";
    of = "string";
  }
}
)");
  auto doc = parse_string(map, "<doc>", "features = [\"a\", 1];");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  auto errors = validate(*doc, *s);
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors.front().code, diag_code::type_mismatch);
  EXPECT_NE(errors.front().message.find("features[1]"), std::string::npos);
}

TEST(ValidatorTest, ValidatesNestedTables) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
fields {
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
  auto doc = parse_string(map, "<doc>", "target { extra = 1; }");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  auto errors = validate(*doc, *s);
  ASSERT_EQ(errors.size(), 2u);
  EXPECT_EQ(errors[0].code, diag_code::missing_key);
  EXPECT_EQ(errors[1].code, diag_code::unknown_key);
}

TEST(ValidatorTest, RootAllowUnknownSuppressesUnknownKeys) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
allow_unknown = true;
fields {
  name {
    type = "string";
  }
}
)");
  auto doc = parse_string(map, "<doc>", "name = \"x\"; extra = 1;");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  EXPECT_TRUE(validate(*doc, *s).empty());
}

TEST(ValidatorTest, TableAllowUnknownSuppressesNestedUnknownKeys) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
fields {
  target {
    type = "table";
    allow_unknown = true;
    fields {
      cpu {
        type = "string";
      }
    }
  }
}
)");
  auto doc = parse_string(map, "<doc>", R"(target { cpu = "x"; extra = 1; })");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  EXPECT_TRUE(validate(*doc, *s).empty());
}

TEST(ValidatorTest, DefaultSatisfiesRequiredField) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
fields {
  name {
    type = "string";
    required = true;
    default = "default-name";
  }
}
)");
  auto doc = parse_string(map, "<doc>", "");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  EXPECT_TRUE(validate(*doc, *s).empty());
}

TEST(ValidatorTest, AppliesTopLevelDefaults) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
fields {
  opt {
    type = "int";
    default = 2;
  }
}
)");
  auto doc = parse_string(map, "<doc>", "");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  apply_defaults(*doc, *s);

  const auto *opt = doc->as_table()->get("opt");
  ASSERT_NE(opt, nullptr);
  ASSERT_NE(opt->as_int(), nullptr);
  EXPECT_EQ(*opt->as_int(), 2);
}

TEST(ValidatorTest, AppliesNestedDefaults) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
fields {
  target {
    type = "table";
    fields {
      opt {
        type = "int";
        default = 2;
      }
    }
  }
}
)");
  auto doc = parse_string(map, "<doc>", "target { }");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  apply_defaults(*doc, *s);

  const auto *target = doc->as_table()->get("target");
  ASSERT_NE(target, nullptr);
  const auto *opt = target->as_table()->get("opt");
  ASSERT_NE(opt, nullptr);
  ASSERT_NE(opt->as_int(), nullptr);
  EXPECT_EQ(*opt->as_int(), 2);
}

TEST(ValidatorTest, RejectsNonTableDocumentRoot) {
  source_map map;
  auto s = parse_schema(map, "<schema>", "fields { }");
  value doc = value_list{1, 2};
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  auto errors = validate(doc, *s);
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors.front().code, diag_code::type_mismatch);
}

TEST(ValidatorTest, ValidatesSchemaAndDocumentFixtures) {
  source_map map;
  auto s = load_schema(map, test::fixture_path("schema/project.schema.orchard"));
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  auto missing =
      load_path(map, test::fixture_path("schema/missing_required.orchard"));
  ASSERT_TRUE(missing.has_value()) << render(missing.error(), map);
  auto missing_errors = validate(*missing, *s);
  ASSERT_EQ(missing_errors.size(), 1u);
  EXPECT_EQ(missing_errors.front().code, diag_code::missing_key);

  auto mismatch =
      load_path(map, test::fixture_path("schema/type_mismatch.orchard"));
  ASSERT_TRUE(mismatch.has_value()) << render(mismatch.error(), map);
  auto mismatch_errors = validate(*mismatch, *s);
  ASSERT_EQ(mismatch_errors.size(), 1u);
  EXPECT_EQ(mismatch_errors.front().code, diag_code::type_mismatch);
}

TEST(ValidatorTest, ValidatesListsOfTables) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
fields {
  items {
    type = "list";
    of = "table";
    fields {
      name {
        type = "string";
        required = true;
      }
    }
  }
}
)");
  auto doc = parse_string(map, "<doc>",
                          R"(items = [{ name = "a"; }, { name = "b"; }];)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  EXPECT_TRUE(validate(*doc, *s).empty());
}

TEST(ValidatorTest, ReportsNestedErrorsInListsOfTables) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
fields {
  items {
    type = "list";
    of = "table";
    fields {
      name {
        type = "string";
        required = true;
      }
    }
  }
}
)");
  auto doc = parse_string(map, "<doc>",
                          R"(items = [{ name = 1; }, { extra = 2; }];)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  auto errors = validate(*doc, *s);
  ASSERT_EQ(errors.size(), 3u);
  EXPECT_EQ(errors[0].code, diag_code::type_mismatch);
  EXPECT_NE(errors[0].message.find("items[0].name"), std::string::npos);
  EXPECT_EQ(errors[1].code, diag_code::missing_key);
  EXPECT_NE(errors[1].message.find("items[1].name"), std::string::npos);
  EXPECT_EQ(errors[2].code, diag_code::unknown_key);
  EXPECT_NE(errors[2].message.find("items[1].extra"), std::string::npos);
}

TEST(ValidatorTest, ListOfTablesCanAllowUnknownKeys) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
fields {
  items {
    type = "list";
    of = "table";
    allow_unknown = true;
    fields {
      name {
        type = "string";
      }
    }
  }
}
)");
  auto doc =
      parse_string(map, "<doc>", R"(items = [{ name = "a"; extra = 1; }];)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  EXPECT_TRUE(validate(*doc, *s).empty());
}

TEST(ValidatorTest, AppliesDefaultsInsideListsOfTables) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
fields {
  items {
    type = "list";
    of = "table";
    fields {
      name {
        type = "string";
        required = true;
      }

      enabled {
        type = "bool";
        default = true;
      }
    }
  }
}
)");
  auto doc = parse_string(map, "<doc>",
                          R"(items = [{ name = "a"; }, { name = "b"; }];)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  apply_defaults(*doc, *s);

  const auto *items = doc->as_table()->get("items")->as_list();
  ASSERT_NE(items, nullptr);
  ASSERT_EQ(items->size(), 2u);
  for (const auto &item : *items) {
    const auto *enabled = item.as_table()->get("enabled");
    ASSERT_NE(enabled, nullptr);
    EXPECT_TRUE(*enabled->as_bool());
  }
}

TEST(ValidatorTest, AppliesDefaultListsOfTables) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
fields {
  items {
    type = "list";
    of = "table";
    default = [{ name = "x"; }];
    fields {
      name {
        type = "string";
        required = true;
      }

      enabled {
        type = "bool";
        default = true;
      }
    }
  }
}
)");
  auto doc = parse_string(map, "<doc>", "");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  apply_defaults(*doc, *s);

  const auto *items = doc->as_table()->get("items")->as_list();
  ASSERT_NE(items, nullptr);
  ASSERT_EQ(items->size(), 1u);
  const auto *item = (*items)[0].as_table();
  ASSERT_NE(item, nullptr);
  EXPECT_EQ(*item->get("name")->as_string(), "x");
  EXPECT_TRUE(*item->get("enabled")->as_bool());
}
