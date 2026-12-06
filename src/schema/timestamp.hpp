#pragma once

#include <string_view>

namespace orchard::dot::detail {

// Returns true when `text` is a valid RFC 3339 date-time:
// `YYYY-MM-DDTHH:MM:SS[.frac](Z|±HH:MM)`. The `T`/`Z` separators also accept
// lowercase. Ranges are checked: month 01-12, day 01 to the month length
// (leap years are divisible by 4, except centuries, unless divisible by
// 400), hour 00-23, minute/second 00-59 (leap second 60 is rejected),
// offset hour 00-23 and offset minute 00-59. Anything else (date-only
// strings, space separators, missing timezones) is rejected.
[[nodiscard]] bool is_valid_timestamp(std::string_view text) noexcept;

} // namespace orchard::dot::detail
