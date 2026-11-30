#include <gtest/gtest.h>

#include <cstdint>
#include <orchard/dot/base/span.hpp>

using orchard::dot::file_id;
using orchard::dot::no_file;
using orchard::dot::no_span;
using orchard::dot::source_span;

TEST(SourceSpan, DefaultIsEmptyAndHasNoFile) {
  constexpr source_span s{};
  EXPECT_EQ(s.file, no_file);
  EXPECT_EQ(s.begin, 0u);
  EXPECT_EQ(s.end, 0u);
  EXPECT_FALSE(s.has_file());
  EXPECT_EQ(s.size(), 0u);
}

TEST(SourceSpan, NoFileSentinelIsAllOnes) {
  EXPECT_EQ(no_file, std::numeric_limits<file_id>::max());
}

TEST(SourceSpan, NoSpanEqualsDefault) {
  EXPECT_EQ(no_span, source_span{});
  EXPECT_FALSE(no_span.has_file());
  EXPECT_EQ(no_span.size(), 0u);
}

TEST(SourceSpan, HasFileTrueForRealFileIds) {
  EXPECT_TRUE((source_span{.file = 0}).has_file());
  EXPECT_TRUE((source_span{.file = 7}).has_file());
  EXPECT_TRUE((source_span{.file = no_file - 1}).has_file());
}

TEST(SourceSpan, HasFileFalseForSentinel) {
  EXPECT_FALSE((source_span{.file = no_file}).has_file());
}

TEST(SourceSpan, SizeIsEndMinusBegin) {
  EXPECT_EQ((source_span{.file = 1, .begin = 3, .end = 10}).size(), 7u);
  EXPECT_EQ((source_span{.file = 1, .begin = 0, .end = 1}).size(), 1u);
}

TEST(SourceSpan, ZeroLengthSpanAtNonZeroOffset) {
  constexpr source_span s{.file = 1, .begin = 42, .end = 42};
  EXPECT_EQ(s.size(), 0u);
  EXPECT_TRUE(s.has_file());
}

TEST(SourceSpan, SizeHandlesLargeOffsets) {
  constexpr std::uint32_t max = std::numeric_limits<std::uint32_t>::max();
  EXPECT_EQ((source_span{.file = 0, .begin = 0, .end = max}).size(), max);
  EXPECT_EQ((source_span{.file = 0, .begin = max - 1, .end = max}).size(), 1u);
}

TEST(SourceSpan, EqualityComparesAllFields) {
  constexpr source_span a{.file = 1, .begin = 2, .end = 5};
  EXPECT_EQ(a, (source_span{.file = 1, .begin = 2, .end = 5}));
  EXPECT_NE(a, (source_span{.file = 2, .begin = 2, .end = 5}));
  EXPECT_NE(a, (source_span{.file = 1, .begin = 3, .end = 5}));
  EXPECT_NE(a, (source_span{.file = 1, .begin = 2, .end = 6}));
}

TEST(SourceSpan, UsableInConstantExpressions) {
  constexpr source_span s{.file = 3, .begin = 4, .end = 9};
  static_assert(s.has_file());
  static_assert(s.size() == 5);
  static_assert(s == source_span{.file = 3, .begin = 4, .end = 9});
  static_assert(!no_span.has_file());
  SUCCEED();
}
