#include <gtest/gtest.h>

#include <orchard/dot/syntax/lexer.hpp>
#include <string_view>

using namespace orchard::dot;

TEST(LexerTest, LexesPunctuationAndEof) {
  auto tokens = lexer("= ; , { } [ ]").lex();
  ASSERT_TRUE(tokens.has_value());

  ASSERT_EQ(tokens->size(), 8u);
  EXPECT_EQ((*tokens)[0].type, token_type::equals);
  EXPECT_EQ((*tokens)[1].type, token_type::semi_colon);
  EXPECT_EQ((*tokens)[2].type, token_type::comma);
  EXPECT_EQ((*tokens)[3].type, token_type::left_brace);
  EXPECT_EQ((*tokens)[4].type, token_type::right_brace);
  EXPECT_EQ((*tokens)[5].type, token_type::left_bracket);
  EXPECT_EQ((*tokens)[6].type, token_type::right_bracket);
  EXPECT_EQ((*tokens)[7].type, token_type::eof);
}

TEST(LexerTest, LexesIdentifiersAndKeywordSpellings) {
  auto tokens = lexer("foo _bar true false").lex();
  ASSERT_TRUE(tokens.has_value());

  ASSERT_EQ(tokens->size(), 5u);
  EXPECT_EQ((*tokens)[0].content, "foo");
  EXPECT_EQ((*tokens)[1].content, "_bar");
  EXPECT_EQ((*tokens)[2].content, "true");
  EXPECT_EQ((*tokens)[3].content, "false");

  for (std::size_t i = 0; i < 4; ++i)
    EXPECT_EQ((*tokens)[i].type, token_type::identifier);
}

TEST(LexerTest, LexesIntegerAndFloatLiterals) {
  auto tokens = lexer("42 -7 +3 0.75 -2.5e3").lex();
  ASSERT_TRUE(tokens.has_value());

  ASSERT_EQ(tokens->size(), 6u);
  EXPECT_EQ((*tokens)[0].type, token_type::integer_literal);
  EXPECT_EQ((*tokens)[1].type, token_type::integer_literal);
  EXPECT_EQ((*tokens)[2].type, token_type::integer_literal);
  EXPECT_EQ((*tokens)[3].type, token_type::float_literal);
  EXPECT_EQ((*tokens)[4].type, token_type::float_literal);
  EXPECT_EQ((*tokens)[4].content, "-2.5e3");
}

TEST(LexerTest, LexesEscapedString) {
  auto tokens = lexer(R"("say \"hi\"\n")").lex();
  ASSERT_TRUE(tokens.has_value());

  ASSERT_EQ(tokens->size(), 2u);
  EXPECT_EQ((*tokens)[0].type, token_type::string_literal);
  EXPECT_EQ((*tokens)[0].content, R"("say \"hi\"\n")");
}

TEST(LexerTest, SkipsCommentsAndWhitespace) {
  auto tokens = lexer("# comment\n\n  foo").lex();
  ASSERT_TRUE(tokens.has_value());

  ASSERT_EQ(tokens->size(), 2u);
  EXPECT_EQ((*tokens)[0].type, token_type::identifier);
  EXPECT_EQ((*tokens)[0].content, "foo");
}

TEST(LexerTest, LexesColonAndQuestion) {
  auto tokens = lexer("name: string?;").lex();
  ASSERT_TRUE(tokens.has_value());

  ASSERT_EQ(tokens->size(), 6u);
  EXPECT_EQ((*tokens)[0].type, token_type::identifier);
  EXPECT_EQ((*tokens)[1].type, token_type::colon);
  EXPECT_EQ((*tokens)[2].type, token_type::identifier);
  EXPECT_EQ((*tokens)[3].type, token_type::question);
  EXPECT_EQ((*tokens)[4].type, token_type::semi_colon);
  EXPECT_EQ((*tokens)[5].type, token_type::eof);
}

TEST(LexerTest, ReportsUnterminatedString) {
  auto tokens = lexer("\"oops").lex();
  ASSERT_FALSE(tokens.has_value());
  EXPECT_EQ(tokens.error().code, diag_code::unterminated_string);
}

TEST(LexerTest, ReportsNewlineInString) {
  auto tokens = lexer("\"a\nb\"").lex();
  ASSERT_FALSE(tokens.has_value());
  EXPECT_EQ(tokens.error().code, diag_code::newline_in_string);
}

TEST(LexerTest, ReportsInvalidEscape) {
  auto tokens = lexer(R"("a\q")").lex();
  ASSERT_FALSE(tokens.has_value());
  EXPECT_EQ(tokens.error().code, diag_code::invalid_escape);
}

TEST(LexerTest, ReportsMalformedNumber) {
  auto tokens = lexer("12abc").lex();
  ASSERT_FALSE(tokens.has_value());
  EXPECT_EQ(tokens.error().code, diag_code::malformed_number);
}

TEST(LexerTest, ReportsUnexpectedCharacter) {
  auto tokens = lexer("@").lex();
  ASSERT_FALSE(tokens.has_value());
  EXPECT_EQ(tokens.error().code, diag_code::unexpected_character);
}
