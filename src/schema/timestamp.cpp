#include "timestamp.hpp"

#include <cstddef>

namespace orchard::dot::detail {

namespace {

constexpr bool is_digit(char c) noexcept {
  return c >= '0' && c <= '9';
}

constexpr int digit_value(char c) noexcept {
  return static_cast<int>(c - '0');
}

// Reads exactly two ASCII digits at `text[pos]`/`text[pos + 1]`; returns
// false when out of range or not digits.
bool read_pair(std::string_view text, std::size_t pos, int &out) noexcept {
  if (pos + 2 > text.size())
    return false;

  const char hi = text[pos];
  const char lo = text[pos + 1];
  if (!is_digit(hi) || !is_digit(lo))
    return false;

  out = digit_value(hi) * 10 + digit_value(lo);
  return true;
}

constexpr bool is_leap_year(int year) noexcept {
  return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

int month_length(int year, int month) noexcept {
  switch (month) {
  case 2:
    return is_leap_year(year) ? 29 : 28;
  case 4:
  case 6:
  case 9:
  case 11:
    return 30;
  default:
    return 31;
  }
}

} // namespace

bool is_valid_timestamp(std::string_view text) noexcept {
  // The shortest valid value is `YYYY-MM-DDTHH:MM:SSZ` (20 bytes).
  if (text.size() < 20)
    return false;

  // Year: any four ASCII digits (no range check).
  for (std::size_t i = 0; i < 4; ++i) {
    if (!is_digit(text[i]))
      return false;
  }
  const int year = digit_value(text[0]) * 1000 + digit_value(text[1]) * 100 +
                   digit_value(text[2]) * 10 + digit_value(text[3]);

  if (text[4] != '-')
    return false;

  int month = 0;
  if (!read_pair(text, 5, month) || month < 1 || month > 12)
    return false;

  if (text[7] != '-')
    return false;

  int day = 0;
  if (!read_pair(text, 8, day) || day < 1 || day > month_length(year, month))
    return false;

  const char sep = text[10];
  if (sep != 'T' && sep != 't')
    return false;

  int hour = 0;
  if (!read_pair(text, 11, hour) || hour > 23)
    return false;

  if (text[13] != ':')
    return false;

  int minute = 0;
  if (!read_pair(text, 14, minute) || minute > 59)
    return false;

  if (text[16] != ':')
    return false;

  int second = 0;
  if (!read_pair(text, 17, second) || second > 59)
    return false;

  std::size_t pos = 19;

  // Optional fractional second: `.` followed by 1+ digits.
  if (pos < text.size() && text[pos] == '.') {
    ++pos;
    const std::size_t frac_begin = pos;
    while (pos < text.size() && is_digit(text[pos]))
      ++pos;
    if (pos == frac_begin)
      return false;
  }

  if (pos >= text.size())
    return false;

  // Timezone: `Z`/`z`, or a numeric `±HH:MM` offset.
  const char zone = text[pos];
  if (zone == 'Z' || zone == 'z')
    return pos + 1 == text.size();

  if (zone != '+' && zone != '-')
    return false;

  int offset_hour = 0;
  if (!read_pair(text, pos + 1, offset_hour) || offset_hour > 23)
    return false;

  if (pos + 3 >= text.size() || text[pos + 3] != ':')
    return false;

  int offset_minute = 0;
  if (!read_pair(text, pos + 4, offset_minute) || offset_minute > 59)
    return false;

  return pos + 6 == text.size();
}

} // namespace orchard::dot::detail
