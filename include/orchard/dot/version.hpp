#pragma once

#include <string_view>

/// \file version.hpp
/// \brief Library version macros and constants (currently 1.0.0).
///
/// The version follows `COMPATIBILITY.md`: major bumps may break the public
/// C++ API, format, schema semantics, or generated-code shape; minor/patch
/// bumps do not.
namespace orchard::dot {

/// \brief Major version component.
#define ORCHARD_DOT_VERSION_MAJOR 1
/// \brief Minor version component.
#define ORCHARD_DOT_VERSION_MINOR 0
/// \brief Patch version component.
#define ORCHARD_DOT_VERSION_PATCH 0
/// \brief `"major.minor.patch"` string matching the macros above.
#define ORCHARD_DOT_VERSION_STRING "1.0.0"

/// \brief Major version component as a constant (mirrors the macro).
inline constexpr int version_major = ORCHARD_DOT_VERSION_MAJOR;
/// \brief Minor version component as a constant (mirrors the macro).
inline constexpr int version_minor = ORCHARD_DOT_VERSION_MINOR;
/// \brief Patch version component as a constant (mirrors the macro).
inline constexpr int version_patch = ORCHARD_DOT_VERSION_PATCH;
/// \brief Full `"major.minor.patch"` version string.
inline constexpr std::string_view version_string = ORCHARD_DOT_VERSION_STRING;

} // namespace orchard::dot
