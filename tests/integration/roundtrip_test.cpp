#include <gtest/gtest.h>

#include <fixtures.hpp>
#include <orchard/dot.hpp>
#include <string>
#include <vector>

using namespace orchard::dot;

TEST(RoundtripTest, RoundtripsValidFixtures) {
  const std::vector<std::string> fixtures = {
      "valid/empty.orchard",
      "valid/all_types.orchard",
      "valid/cherry.orchard",
      "valid/nested_blocks.orchard",
      "valid/list_of_tables.orchard",
  };

  for (const auto &fixture : fixtures) {
    source_map original_map;
    auto original = load_path(original_map, test::fixture_path(fixture));
    ASSERT_TRUE(original.has_value())
        << fixture << "\n" << render(original.error(), original_map);

    auto text = write(*original);
    ASSERT_TRUE(text.has_value()) << fixture;

    source_map roundtrip_map;
    auto reparsed = parse_string(roundtrip_map, "<roundtrip>", *text);
    ASSERT_TRUE(reparsed.has_value())
        << fixture << "\n" << render(reparsed.error(), roundtrip_map);

    EXPECT_EQ(*original, *reparsed) << fixture;
  }
}

TEST(RoundtripTest, RoundtripsNestedDefaults) {
  source_map map;
  auto doc = parse_string(map, "<inline>", R"(
root {
  child = { value = 1; };
  list = [1, 2, 3,];
}
)");
  ASSERT_TRUE(doc.has_value()) << render(doc.error(), map);

  auto text = write(*doc);
  ASSERT_TRUE(text.has_value());

  source_map roundtrip_map;
  auto reparsed = parse_string(roundtrip_map, "<roundtrip>", *text);
  ASSERT_TRUE(reparsed.has_value()) << render(reparsed.error(), roundtrip_map);
  EXPECT_EQ(*doc, *reparsed);
}
