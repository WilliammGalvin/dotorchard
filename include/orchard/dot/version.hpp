#pragma once

#include <string_view>

#define ORCHARD_DOT_VERSION_MAJOR 1
#define ORCHARD_DOT_VERSION_MINOR 0
#define ORCHARD_DOT_VERSION_PATCH 0
#define ORCHARD_DOT_VERSION_STRING "1.0.0"

namespace orchard::dot {

inline constexpr int version_major = ORCHARD_DOT_VERSION_MAJOR;
inline constexpr int version_minor = ORCHARD_DOT_VERSION_MINOR;
inline constexpr int version_patch = ORCHARD_DOT_VERSION_PATCH;
inline constexpr std::string_view version_string = ORCHARD_DOT_VERSION_STRING;

} // namespace orchard::dot
