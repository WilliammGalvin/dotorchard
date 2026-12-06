#include <gtest/gtest.h>

#include <limits>
#include <orchard/dot.hpp>
#include <orchard/dot/syntax/lexer.hpp>
#include <orchard/dot/syntax/parser.hpp>
#include <string>
#include <utility>

using namespace orchard::dot;

TEST(WriterTest, WritesScalarsAndPreservesOrder) {
  table root;
  root.set("name", "cherry")
      .set("version", 1)
      .set("enabled", true)
      .set("ratio", 0.5);

  auto text = write(value(std::move(root)));
  ASSERT_TRUE(text.has_value());

  EXPECT_EQ(*text, "name = \"cherry\";\n"
                   "version = 1;\n"
                   "enabled = true;\n"
                   "ratio = 0.5;\n");
}

TEST(WriterTest, WritesNestedTables) {
  table root;
  table target;
  target.set("cpu", "x");
  root.set("target", std::move(target));

  auto text = write(value(std::move(root)));
  ASSERT_TRUE(text.has_value());

  EXPECT_EQ(*text, "target {\n"
                   "  cpu = \"x\";\n"
                   "}\n");
}

TEST(WriterTest, WritesEmptyTableInline) {
  table root;
  root.set("empty", table{});

  auto text = write(value(std::move(root)));
  ASSERT_TRUE(text.has_value());

  EXPECT_EQ(*text, "empty { }\n");
}

TEST(WriterTest, WritesInlineList) {
  table root;
  root.set("features", value_list{"a", "b"});

  auto text = write(value(std::move(root)));
  ASSERT_TRUE(text.has_value());

  EXPECT_EQ(*text, "features = [\"a\", \"b\"];\n");
}

TEST(WriterTest, WrapsLongList) {
  table root;
  root.set("values", value_list{"long-one", "long-two"});

  write_options options;
  options.max_inline_width = 10;

  auto text = write(value(std::move(root)), options);
  ASSERT_TRUE(text.has_value());

  EXPECT_EQ(*text, "values = [\n"
                   "  \"long-one\",\n"
                   "  \"long-two\",\n"
                   "];\n");
}

TEST(WriterTest, EscapesStrings) {
  table root;
  root.set("value", std::string("line\n\t\"\\\0", 9));

  auto text = write(value(std::move(root)));
  ASSERT_TRUE(text.has_value());

  EXPECT_NE(text->find("\\n"), std::string::npos);
  EXPECT_NE(text->find("\\t"), std::string::npos);
  EXPECT_NE(text->find("\\\""), std::string::npos);
  EXPECT_NE(text->find("\\\\"), std::string::npos);
  EXPECT_NE(text->find("\\0"), std::string::npos);
}

TEST(WriterTest, RejectsNonTableRoot) {
  value root = value_list{1, 2};

  auto text = write(root);
  ASSERT_FALSE(text.has_value());
  EXPECT_EQ(text.error().code, diag_code::root_not_table);
}

TEST(WriterTest, RejectsInvalidKey) {
  table root;
  root.set("bad key", 1);

  auto text = write(value(std::move(root)));
  ASSERT_FALSE(text.has_value());
  EXPECT_EQ(text.error().code, diag_code::invalid_key);
}

TEST(WriterTest, RejectsNonFiniteFloat) {
  table root;
  root.set("value", std::numeric_limits<double>::infinity());

  auto text = write(value(std::move(root)));
  ASSERT_FALSE(text.has_value());
  EXPECT_EQ(text.error().code, diag_code::non_finite_float);
}

TEST(WriterTest, WriteDocumentEmitsSchemaDirective) {
  table root;
  root.set("name", "cherry");

  schema_directive directive;
  directive.kind = schema_directive_kind::schema_path;
  directive.path = "config.schema.orchard";

  auto text = write_document(directive, value(std::move(root)));
  ASSERT_TRUE(text.has_value());
  EXPECT_EQ(*text, "@schema \"config.schema.orchard\"\n\nname = \"cherry\";\n");
}

TEST(WriterTest, WriteDocumentRoundtripsEveryDirectiveKind) {
  struct directive_case {
    schema_directive_kind kind;
    std::string path;
    std::string tag;
  };

  const directive_case cases[] = {
      {schema_directive_kind::none, {}, {}},
      {schema_directive_kind::schema_path, "schemas/v.schema.orchard", {}},
      {schema_directive_kind::no_schema, {}, {}},
      {schema_directive_kind::contained, {}, {}},
      {schema_directive_kind::custom, {}, "cherry"},
  };

  for (const auto &test_case : cases) {
    table root;
    root.set("name", "x");

    schema_directive directive;
    directive.kind = test_case.kind;
    directive.path = test_case.path;
    directive.tag = test_case.tag;

    auto text = write_document(directive, value(root));
    ASSERT_TRUE(text.has_value()) << static_cast<int>(test_case.kind);

    if (test_case.kind == schema_directive_kind::none) {
      auto plain = write(value(root));
      ASSERT_TRUE(plain.has_value());
      EXPECT_EQ(*text, *plain);
      continue;
    }

    source_map map;
    auto id = map.add("<roundtrip>", *text);
    ASSERT_TRUE(id.has_value());
    auto tokens = lexer(map.get(*id).text(), *id).lex();
    ASSERT_TRUE(tokens.has_value()) << *text;
    auto doc = parse_document(*tokens);
    ASSERT_TRUE(doc.has_value()) << render(doc.error(), map) << *text;

    EXPECT_EQ(doc->directive.kind, test_case.kind) << *text;
    EXPECT_EQ(doc->directive.path, test_case.path) << *text;
    EXPECT_EQ(doc->directive.tag, test_case.tag) << *text;
    EXPECT_EQ(doc->root, value(root)) << *text;
  }
}
