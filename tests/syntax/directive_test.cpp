#include <gtest/gtest.h>

#include <expected>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/syntax/lexer.hpp>
#include <orchard/dot/syntax/parser.hpp>
#include <string>
#include <string_view>

using namespace orchard::dot;

namespace {

std::expected<document, diagnostic> parse_text(std::string_view text) {
  auto tokens = lexer(text, 0).lex();
  if (!tokens)
    return std::unexpected(std::move(tokens.error()));

  return parse_document(*tokens);
}

} // namespace

TEST(DirectiveLexerTest, LexesSchemaDirectiveWithPath) {
  auto tokens = lexer("@schema \"a/b.orchard\"", 0).lex();
  ASSERT_TRUE(tokens.has_value());

  ASSERT_EQ(tokens->size(), 3u);
  EXPECT_EQ((*tokens)[0].type, token_type::directive_schema);
  EXPECT_EQ((*tokens)[0].content, "@schema");
  EXPECT_EQ((*tokens)[1].type, token_type::string_literal);
  EXPECT_EQ((*tokens)[2].type, token_type::eof);
}

TEST(DirectiveLexerTest, LexesNoSchema) {
  auto no_schema = lexer("@no-schema", 0).lex();
  ASSERT_TRUE(no_schema.has_value());
  ASSERT_EQ(no_schema->size(), 2u);
  EXPECT_EQ((*no_schema)[0].type, token_type::directive_no_schema);
  EXPECT_EQ((*no_schema)[0].content, "@no-schema");
}

TEST(DirectiveLexerTest, LexesContainedAsCustomTag) {
  auto contained = lexer("@contained", 0).lex();
  ASSERT_TRUE(contained.has_value());
  ASSERT_EQ(contained->size(), 2u);
  EXPECT_EQ((*contained)[0].type, token_type::directive_custom);
  EXPECT_EQ((*contained)[0].content, "@contained");
}

TEST(DirectiveLexerTest, LexesCustomDirectiveTags) {
  for (const char *tag : {"foo", "schemajunk", "schema-foo", "no_schema",
                          "contained", "containedx", "Schema", "_private",
                          "cherry2"}) {
    // Keep the text alive: token contents are views into it.
    const std::string text = std::string("@") + tag;
    auto tokens = lexer(text, 0).lex();
    ASSERT_TRUE(tokens.has_value()) << tag;
    ASSERT_EQ(tokens->size(), 2u) << tag;
    EXPECT_EQ((*tokens)[0].type, token_type::directive_custom) << tag;
    EXPECT_EQ((*tokens)[0].content, text) << tag;
  }
}

TEST(DirectiveLexerTest, RejectsMalformedDirectives) {
  for (const char *text : {"@", "@123", "@-foo"}) {
    auto tokens = lexer(text, 0).lex();
    ASSERT_FALSE(tokens.has_value()) << text;
    EXPECT_EQ(tokens.error().code, diag_code::unexpected_character) << text;
  }
}

TEST(DirectiveLexerTest, ReusesStringLexingForSchemaPath) {
  auto tokens = lexer("@schema \"a\\\"b\"", 0).lex();
  ASSERT_TRUE(tokens.has_value());
  ASSERT_EQ(tokens->size(), 3u);
  EXPECT_EQ((*tokens)[1].type, token_type::string_literal);

  auto bad = lexer("@schema \"a\nb\"", 0).lex();
  ASSERT_FALSE(bad.has_value());
  EXPECT_EQ(bad.error().code, diag_code::newline_in_string);

  auto unterminated = lexer("@schema \"abc", 0).lex();
  ASSERT_FALSE(unterminated.has_value());
  EXPECT_EQ(unterminated.error().code, diag_code::unterminated_string);
}

TEST(DirectiveParserTest, ParsesSchemaDirective) {
  auto doc = parse_text("@schema \"s/a.orchard\"\nname = \"x\";");
  ASSERT_TRUE(doc.has_value());

  EXPECT_EQ(doc->directive.kind, schema_directive_kind::schema_path);
  EXPECT_EQ(doc->directive.path, "s/a.orchard");
  EXPECT_TRUE(doc->directive.span.size() > 0);

  const auto *root = doc->root.as_table();
  ASSERT_NE(root, nullptr);
  EXPECT_EQ(root->size(), 1u);
  ASSERT_NE(root->get("name"), nullptr);
  EXPECT_EQ(*root->get("name")->as_string(), "x");
  // The directive must not leak into the data model.
  EXPECT_EQ(root->get("schema"), nullptr);
}

TEST(DirectiveParserTest, ParsesNoSchema) {
  auto bare = parse_text("@no-schema");
  ASSERT_TRUE(bare.has_value());
  EXPECT_EQ(bare->directive.kind, schema_directive_kind::no_schema);
  EXPECT_TRUE(bare->directive.path.empty());
  EXPECT_TRUE(bare->root.as_table()->empty());
}

TEST(DirectiveParserTest, ParsesContainedAsCustomTag) {
  auto doc = parse_text("@contained\nname = \"x\";");
  ASSERT_TRUE(doc.has_value());
  EXPECT_EQ(doc->directive.kind, schema_directive_kind::custom);
  EXPECT_EQ(doc->directive.tag, "contained");
  EXPECT_TRUE(doc->directive.path.empty());
  EXPECT_NE(doc->root.as_table()->get("name"), nullptr);
}

TEST(DirectiveParserTest, ParsesCustomDirectiveTag) {
  auto doc = parse_text("@cherry\nname = \"x\";");
  ASSERT_TRUE(doc.has_value());

  EXPECT_EQ(doc->directive.kind, schema_directive_kind::custom);
  EXPECT_EQ(doc->directive.tag, "cherry");
  EXPECT_TRUE(doc->directive.path.empty());
  EXPECT_TRUE(doc->directive.span.size() > 0);

  const auto *root = doc->root.as_table();
  ASSERT_NE(root, nullptr);
  EXPECT_EQ(root->size(), 1u);
  EXPECT_EQ(root->get("cherry"), nullptr);
}

TEST(DirectiveParserTest, DefaultsToNone) {
  auto doc = parse_text("a = 1;");
  ASSERT_TRUE(doc.has_value());
  EXPECT_EQ(doc->directive.kind, schema_directive_kind::none);
  EXPECT_TRUE(doc->directive.path.empty());
}

TEST(DirectiveParserTest, AllowsCommentsAndWhitespaceAroundDirective) {
  auto doc = parse_text("# leading comment\n\n  @cherry  # trailing\n"
                        "name = \"x\";");
  ASSERT_TRUE(doc.has_value());
  EXPECT_EQ(doc->directive.kind, schema_directive_kind::custom);
  EXPECT_EQ(doc->directive.tag, "cherry");
  EXPECT_NE(doc->root.as_table()->get("name"), nullptr);
}

TEST(DirectiveParserTest, DirectiveSpanCoversWholeDirective) {
  auto doc = parse_text("@schema \"a\"");
  ASSERT_TRUE(doc.has_value());
  EXPECT_EQ(doc->directive.span.begin, 0u);
  EXPECT_EQ(doc->directive.span.end, 11u);
}

TEST(DirectiveParserTest, DecodesEscapesInSchemaPath) {
  auto doc = parse_text("@schema \"a\\\"b\"");
  ASSERT_TRUE(doc.has_value());
  EXPECT_EQ(doc->directive.kind, schema_directive_kind::schema_path);
  EXPECT_EQ(doc->directive.path, "a\"b");
}

TEST(DirectiveParserTest, RejectsSchemaDirectiveWithoutPath) {
  auto missing = parse_text("@schema");
  ASSERT_FALSE(missing.has_value());
  EXPECT_EQ(missing.error().code, diag_code::unexpected_token);

  auto wrong_type = parse_text("@schema 123;");
  ASSERT_FALSE(wrong_type.has_value());
  EXPECT_EQ(wrong_type.error().code, diag_code::unexpected_token);
}

TEST(DirectiveParserTest, RejectsDuplicateOrCombinedDirectives) {
  for (const char *text : {"@no-schema @cherry",
                           "@cherry @no-schema",
                           "@schema \"a\" @schema \"b\"",
                           "@schema \"a\" @no-schema",
                           "@schema \"a\" @cherry",
                           "@no-schema @no-schema",
                           "@cherry @no-schema",
                           "@no-schema @cherry",
                           "@cherry @cherry"}) {
    auto doc = parse_text(text);
    ASSERT_FALSE(doc.has_value()) << text;
    EXPECT_EQ(doc.error().code, diag_code::unexpected_token) << text;
  }
}

TEST(DirectiveParserTest, RejectsDirectiveAfterContent) {
  for (const char *text : {"a = 1; @no-schema",
                           "a = 1; @schema \"s.orchard\"",
                           "target { cpu = \"x\"; } @cherry",
                           "a = 1; @cherry"}) {
    auto doc = parse_text(text);
    ASSERT_FALSE(doc.has_value()) << text;
    EXPECT_EQ(doc.error().code, diag_code::unexpected_token) << text;
  }
}

TEST(DirectiveParserTest, RejectsDirectiveInsideTablesAndValues) {
  auto in_table = parse_text("target { @no-schema }");
  ASSERT_FALSE(in_table.has_value());
  EXPECT_EQ(in_table.error().code, diag_code::unexpected_token);

  auto in_value = parse_text("a = @schema;");
  ASSERT_FALSE(in_value.has_value());
  EXPECT_EQ(in_value.error().code, diag_code::unexpected_token);

  auto in_list = parse_text("a = [@no-schema];");
  ASSERT_FALSE(in_list.has_value());
  EXPECT_EQ(in_list.error().code, diag_code::unexpected_token);

  auto custom_in_table = parse_text("target { @cherry }");
  ASSERT_FALSE(custom_in_table.has_value());
  EXPECT_EQ(custom_in_table.error().code, diag_code::unexpected_token);

  auto custom_in_value = parse_text("a = @cherry;");
  ASSERT_FALSE(custom_in_value.has_value());
  EXPECT_EQ(custom_in_value.error().code, diag_code::unexpected_token);
}

TEST(DirectiveParserTest, LegacyParseKeepsWorkingWithDirectives) {
  auto tokens = lexer("@no-schema\na = 1;", 0).lex();
  ASSERT_TRUE(tokens.has_value());

  auto doc = parse(*tokens);
  ASSERT_TRUE(doc.has_value());
  EXPECT_NE(doc->as_table()->get("a"), nullptr);
}
