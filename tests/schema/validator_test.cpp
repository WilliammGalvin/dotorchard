#include <gtest/gtest.h>

#include <fixtures.hpp>
#include <orchard/dot.hpp>
#include <string>

using namespace orchard::dot;

TEST(ValidatorTest, ReportsMissingRequiredKey) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(name: string;)");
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
  auto s = parse_schema(map, "<schema>", R"(name: string;)");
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
  auto s = parse_schema(map, "<schema>", R"(name: string;)");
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
level: int? {
  min = 0;
  max = 3;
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
mode: string? {
  one_of = ["debug", "release"];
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
features: list? {
  of = "string";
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
target: table {
  cpu: string;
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
name: string?;
)");
  auto doc = parse_string(map, "<doc>", "name = \"x\"; extra = 1;");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  EXPECT_TRUE(validate(*doc, *s).empty());
}

TEST(ValidatorTest, TableAllowUnknownSuppressesNestedUnknownKeys) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
target: table {
  allow_unknown = true;
  cpu: string?;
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
name: string {
  default = "default-name";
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
opt: int? {
  default = 2;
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
target: table? {
  opt: int? {
    default = 2;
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
  auto s = parse_schema(map, "<schema>", "name: string;");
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
items: list? {
  of = "table";

  name: string;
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
items: list? {
  of = "table";

  name: string;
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
items: list? {
  of = "table";
  allow_unknown = true;

  name: string?;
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
items: list? {
  of = "table";

  name: string;

  enabled: bool? {
    default = true;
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
items: list? {
  of = "table";
  default = [{ name = "x"; }];

  name: string;

  enabled: bool? {
    default = true;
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

TEST(ValidatorTest, ReportsStringLengthViolations) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
name: string? {
  min_length = 3;
  max_length = 5;
}
)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  auto short_doc = parse_string(map, "<short>", R"(name = "ab";)");
  ASSERT_TRUE(short_doc.has_value()) << render(short_doc.error(), map);
  auto short_errors = validate(*short_doc, *s);
  ASSERT_EQ(short_errors.size(), 1u);
  EXPECT_EQ(short_errors.front().code, diag_code::out_of_range);
  EXPECT_NE(short_errors.front().message.find("minimum length"),
            std::string::npos);

  auto long_doc = parse_string(map, "<long>", R"(name = "abcdef";)");
  ASSERT_TRUE(long_doc.has_value()) << render(long_doc.error(), map);
  auto long_errors = validate(*long_doc, *s);
  ASSERT_EQ(long_errors.size(), 1u);
  EXPECT_EQ(long_errors.front().code, diag_code::out_of_range);
  EXPECT_NE(long_errors.front().message.find("maximum length"),
            std::string::npos);
}

TEST(ValidatorTest, ReportsListSizeAndUniquenessViolations) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
tags: list? {
  of = "string";
  min_items = 1;
  max_items = 2;
  unique = true;
}
)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  auto empty_doc = parse_string(map, "<empty>", "tags = [];");
  ASSERT_TRUE(empty_doc.has_value()) << render(empty_doc.error(), map);
  auto empty_errors = validate(*empty_doc, *s);
  ASSERT_EQ(empty_errors.size(), 1u);
  EXPECT_EQ(empty_errors.front().code, diag_code::out_of_range);
  EXPECT_NE(empty_errors.front().message.find("minimum items"),
            std::string::npos);

  auto large_doc = parse_string(map, "<large>", R"(tags = ["a", "b", "c"];)");
  ASSERT_TRUE(large_doc.has_value()) << render(large_doc.error(), map);
  auto large_errors = validate(*large_doc, *s);
  ASSERT_EQ(large_errors.size(), 1u);
  EXPECT_EQ(large_errors.front().code, diag_code::out_of_range);
  EXPECT_NE(large_errors.front().message.find("maximum items"),
            std::string::npos);

  auto duplicate_doc =
      parse_string(map, "<duplicate>", R"(tags = ["a", "a"];)");
  ASSERT_TRUE(duplicate_doc.has_value()) << render(duplicate_doc.error(), map);
  auto duplicate_errors = validate(*duplicate_doc, *s);
  ASSERT_EQ(duplicate_errors.size(), 1u);
  EXPECT_EQ(duplicate_errors.front().code, diag_code::duplicate_item);
}

TEST(ValidatorTest, AcceptsValuesAtConstraintBoundaries) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
name: string? {
  min_length = 3;
  max_length = 5;
}

tags: list? {
  of = "string";
  min_items = 1;
  max_items = 2;
  unique = true;
}
)");
  auto doc = parse_string(map, "<doc>", R"(name = "abcd"; tags = ["a", "b"];)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  EXPECT_TRUE(validate(*doc, *s).empty());
}

TEST(ValidatorTest, NumberAcceptsIntAndFloat) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
count: number? {
  min = 0;
  max = 10;
}
)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  for (const char *text : {"count = 5;", "count = 5.5;"}) {
    auto doc = parse_string(map, "<doc>", text);
    ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);
    EXPECT_TRUE(validate(*doc, *s).empty()) << text;
  }

  auto low_doc = parse_string(map, "<low>", "count = -1;");
  ASSERT_TRUE(low_doc.has_value()) << render(low_doc.error(), map);
  auto low_errors = validate(*low_doc, *s);
  ASSERT_EQ(low_errors.size(), 1u);
  EXPECT_EQ(low_errors.front().code, diag_code::out_of_range);

  auto bad_doc = parse_string(map, "<bad>", R"(count = "many";)");
  ASSERT_TRUE(bad_doc.has_value()) << render(bad_doc.error(), map);
  auto bad_errors = validate(*bad_doc, *s);
  ASSERT_EQ(bad_errors.size(), 1u);
  EXPECT_EQ(bad_errors.front().code, diag_code::type_mismatch);
}

TEST(ValidatorTest, NumberUsesFloatBoundsWhenPresent) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
ratio: number? {
  min = 0.5;
  max = 1.5;
}
)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  auto valid = parse_string(map, "<valid>", "ratio = 1;");
  ASSERT_TRUE(valid.has_value()) << render(valid.error(), map);
  EXPECT_TRUE(validate(*valid, *s).empty());

  auto invalid = parse_string(map, "<invalid>", "ratio = 0;");
  ASSERT_TRUE(invalid.has_value()) << render(invalid.error(), map);
  auto errors = validate(*invalid, *s);
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors.front().code, diag_code::out_of_range);
}

TEST(ValidatorTest, AnyAcceptsEveryValueKind) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
payload: any?;
)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  for (const char *text :
       {"payload = 1;", "payload = 1.5;", "payload = true;",
        R"(payload = "text";)", "payload = [1, 2];", "payload = { a = 1; };"}) {
    auto doc = parse_string(map, "<doc>", text);
    ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);
    EXPECT_TRUE(validate(*doc, *s).empty()) << text;
  }
}

TEST(ValidatorTest, AcceptsValidTimestamps) {
  source_map map;
  auto s = parse_schema(map, "<schema>", "when: timestamp?;");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  const char *valid[] = {
      "\"2026-12-06T13:00:00Z\"",
      "\"2024-02-29T00:00:00Z\"", // leap day
      "\"2000-02-29T23:59:59Z\"", // century leap year
      "\"2026-12-06T13:00:00+05:30\"", // positive offset
      "\"2026-12-06T13:00:00-08:00\"", // negative offset
      "\"2026-12-06t13:00:00z\"",     // lowercase separators
      "\"2026-12-06T13:00:00.1Z\"",   // fractional second
      "\"2026-12-06T13:00:00.123456789+00:00\"",
  };
  for (const char *text : valid) {
    auto doc = parse_string(map, "<doc>", std::string("when = ") + text + ";");
    ASSERT_TRUE(doc.has_value()) << render(doc.error(), map) << text;
    EXPECT_TRUE(validate(*doc, *s).empty()) << text;
  }
}

TEST(ValidatorTest, RejectsInvalidTimestamps) {
  source_map map;
  auto s = parse_schema(map, "<schema>", "when: timestamp?;");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  const char *invalid[] = {
      "\"2026-13-01T00:00:00Z\"",   // month 13
      "\"2026-00-10T00:00:00Z\"",   // month 00
      "\"2026-12-32T00:00:00Z\"",   // day 32
      "\"2026-04-31T00:00:00Z\"",   // April has 30 days
      "\"2026-02-30T00:00:00Z\"",   // February 30
      "\"2023-02-29T00:00:00Z\"",   // non-leap February 29
      "\"1900-02-29T00:00:00Z\"",   // century non-leap year
      "\"2026-12-06T24:00:00Z\"",   // hour 24
      "\"2026-12-06T13:60:00Z\"",   // minute 60
      "\"2026-12-06T13:00:60Z\"",   // leap second 60
      "\"2026-12-06T13:00:00+24:00\"", // bad offset hour
      "\"2026-12-06T13:00:00+00:60\"", // bad offset minute
      "\"2026-12-06T13:00:00+0000\"",  // offset without colon
      "\"2026-12-06\"",                 // date-only
      "\"2026-12-06 13:00:00Z\"",       // space separator
      "\"2026-12-06T13:00:00\"",        // missing timezone
      "\"2026-12-06T13:00:00.\"",       // empty fractional part
      "\"\"",                            // empty string
  };
  for (const char *text : invalid) {
    auto doc = parse_string(map, "<doc>", std::string("when = ") + text + ";");
    ASSERT_TRUE(doc.has_value()) << render(doc.error(), map) << text;
    auto errors = validate(*doc, *s);
    ASSERT_EQ(errors.size(), 1u) << text;
    EXPECT_EQ(errors.front().code, diag_code::invalid_timestamp) << text;
  }
}

TEST(ValidatorTest, RejectsNonStringTimestamps) {
  source_map map;
  auto s = parse_schema(map, "<schema>", "when: timestamp?;");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  const char *texts[] = {
      "when = 1;",
      "when = 1.5;",
      "when = true;",
      "when = [1];",
      "when = { a = 1; };",
  };
  for (const char *text : texts) {
    auto doc = parse_string(map, "<doc>", text);
    ASSERT_TRUE(doc.has_value()) << render(doc.error(), map) << text;
    auto errors = validate(*doc, *s);
    ASSERT_EQ(errors.size(), 1u) << text;
    EXPECT_EQ(errors.front().code, diag_code::type_mismatch) << text;
  }
}

TEST(ValidatorTest, RejectsBadTimestampDefault) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
when: timestamp? {
  default = "2026-13-01T00:00:00Z";
}
)");

  ASSERT_FALSE(s.has_value());
  ASSERT_FALSE(s.error().empty());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
}

TEST(ValidatorTest, EnforcesTimestampLengthLimits) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
when: timestamp? {
  max_length = 20;
}
)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  auto doc =
      parse_string(map, "<doc>", "when = \"2026-12-06T13:00:00.123Z\";");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);
  auto errors = validate(*doc, *s);
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors.front().code, diag_code::out_of_range);
}

TEST(ValidatorTest, ValidatesTimestampOneOf) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
when: timestamp? {
  one_of = ["2026-12-06T13:00:00Z"];
}
)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  auto good = parse_string(map, "<good>", "when = \"2026-12-06T13:00:00Z\";");
  ASSERT_TRUE(good.has_value()) << render(good.error(), map);
  EXPECT_TRUE(validate(*good, *s).empty());

  auto bad = parse_string(map, "<bad>", "when = \"2026-12-07T13:00:00Z\";");
  ASSERT_TRUE(bad.has_value()) << render(bad.error(), map);
  auto errors = validate(*bad, *s);
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors.front().code, diag_code::not_one_of);
}

TEST(ValidatorTest, ReportsBadTimestampListElements) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
stamps: list? {
  of = "timestamp";
}
)");
  auto doc = parse_string(map, "<doc>",
                          "stamps = [\"2026-01-02T03:04:05Z\", \"nope\"];");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  auto errors = validate(*doc, *s);
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors.front().code, diag_code::invalid_timestamp);
  EXPECT_NE(errors.front().message.find("stamps[1]"), std::string::npos);
}

TEST(ValidatorTest, EnumAcceptsOnlyDeclaredMembers) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
@enum region { us_east, us_west, eu_central }
home: region? {
  default = "us_west";
}
)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  auto empty = parse_string(map, "<empty>", "");
  ASSERT_TRUE(empty.has_value()) << render(empty.error(), map);
  apply_defaults(*empty, *s);
  const auto *home = empty->as_table()->get("home");
  ASSERT_NE(home, nullptr);
  ASSERT_NE(home->as_string(), nullptr);
  EXPECT_EQ(*home->as_string(), "us_west");
  EXPECT_TRUE(validate(*empty, *s).empty());

  auto valid = parse_string(map, "<valid>", R"(home = "eu_central";)");
  ASSERT_TRUE(valid.has_value()) << render(valid.error(), map);
  EXPECT_TRUE(validate(*valid, *s).empty());

  auto invalid = parse_string(map, "<invalid>", R"(home = "moon";)");
  ASSERT_TRUE(invalid.has_value()) << render(invalid.error(), map);
  auto errors = validate(*invalid, *s);
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors.front().code, diag_code::not_one_of);
}

TEST(ValidatorTest, RejectsEnumDefaultOutsideMembers) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
@enum region { us_east, us_west }
home: region? {
  default = "moon";
}
)");

  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("default"), std::string::npos);
}

TEST(ValidatorTest, AliasConstraintsApplyAtUseSite) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
@type port int {
  min = 1;
  max = 65535;
}
proxy: port?;
)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  auto good = parse_string(map, "<good>", "proxy = 8080;");
  ASSERT_TRUE(good.has_value()) << render(good.error(), map);
  EXPECT_TRUE(validate(*good, *s).empty());

  for (const char *text : {"proxy = 0;", "proxy = 70000;"}) {
    auto bad = parse_string(map, "<bad>", text);
    ASSERT_TRUE(bad.has_value()) << render(bad.error(), map) << text;
    auto errors = validate(*bad, *s);
    ASSERT_EQ(errors.size(), 1u) << text;
    EXPECT_EQ(errors.front().code, diag_code::out_of_range) << text;
  }
}

TEST(ValidatorTest, AliasChainResolvesConstraints) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
@type port int {
  min = 1;
  max = 65535;
}
@type proxy_port port {
  max = 9000;
}
proxy: proxy_port;
)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  auto good = parse_string(map, "<good>", "proxy = 8080;");
  ASSERT_TRUE(good.has_value()) << render(good.error(), map);
  EXPECT_TRUE(validate(*good, *s).empty());

  auto high = parse_string(map, "<high>", "proxy = 10000;");
  ASSERT_TRUE(high.has_value()) << render(high.error(), map);
  auto high_errors = validate(*high, *s);
  ASSERT_EQ(high_errors.size(), 1u);
  EXPECT_EQ(high_errors.front().code, diag_code::out_of_range);
  EXPECT_NE(high_errors.front().message.find("9000"), std::string::npos);

  auto low = parse_string(map, "<low>", "proxy = 0;");
  ASSERT_TRUE(low.has_value()) << render(low.error(), map);
  auto low_errors = validate(*low, *s);
  ASSERT_EQ(low_errors.size(), 1u);
  EXPECT_EQ(low_errors.front().code, diag_code::out_of_range);
}

TEST(ValidatorTest, AliasMergedDefaultsAndUseSiteOverrides) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
@type level int {
  min = 1;
  max = 3;
  default = 2;
}
a: level;
b: level {
  max = 1;
  default = 1;
}
)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  auto doc = parse_string(map, "<doc>", "");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);
  apply_defaults(*doc, *s);

  ASSERT_EQ(*doc->as_table()->get("a")->as_int(), 2);
  ASSERT_EQ(*doc->as_table()->get("b")->as_int(), 1);
  EXPECT_TRUE(validate(*doc, *s).empty());

  auto bad = parse_string(map, "<bad>", "b = 2;");
  ASSERT_TRUE(bad.has_value()) << render(bad.error(), map);
  auto errors = validate(*bad, *s);
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors.front().code, diag_code::out_of_range);
}

TEST(ValidatorTest, NestedTableAliasProvidesFields) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
@type endpoint table {
  host: string;
  port: int {
    min = 1;
    max = 65535;
  }
}
backend: endpoint;
)");
  ASSERT_TRUE(s.has_value()) << render_all(s.error(), map);

  auto good = parse_string(map, "<good>",
                           R"(backend { host = "db"; port = 5432; })");
  ASSERT_TRUE(good.has_value()) << render(good.error(), map);
  EXPECT_TRUE(validate(*good, *s).empty());

  auto bad = parse_string(map, "<bad>", R"(backend { host = "db"; })");
  ASSERT_TRUE(bad.has_value()) << render(bad.error(), map);
  auto errors = validate(*bad, *s);
  ASSERT_EQ(errors.size(), 1u);
  EXPECT_EQ(errors.front().code, diag_code::missing_key);
  EXPECT_NE(errors.front().message.find("backend.port"), std::string::npos);
}

TEST(ValidatorTest, RejectsAliasNameInListOf) {
  source_map map;
  auto s = parse_schema(map, "<schema>", R"(
@type port int {
  min = 1;
}
ports: list? {
  of = "port";
}
)");

  ASSERT_FALSE(s.has_value());
  EXPECT_EQ(s.error().front().code, diag_code::invalid_schema);
  EXPECT_NE(s.error().front().message.find("unknown list type"),
            std::string::npos);
}
