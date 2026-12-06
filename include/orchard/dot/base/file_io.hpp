#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

/// \file file_io.hpp
/// \brief Filesystem vocabulary: `.orchard` paths, I/O errors, file reading.
namespace orchard::dot {

/// \brief A filesystem path to an `.orchard` file.
///
/// This is an alias for `std::filesystem::path`. Loaders such as
/// `load_path()`, `load_schema()`, and `load()`
/// require the extension to be exactly `.orchard` and report
/// `io_error::not_orchard_file` otherwise.
using file_path = std::filesystem::path;

/// \brief Reasons a file could not be read.
///
/// Returned by `read_text_file()` and `source_map::add()` /
/// `source_map::add_file()`. They are rendered into a `diagnostic` with
/// `make_io_error()`.
enum class io_error : std::uint8_t {
  /// \brief The path does not exist.
  not_found,
  /// \brief The path does not end in exactly `.orchard`.
  not_orchard_file,
  /// \brief The file could not be opened (permissions, not a regular file, ...).
  failed_to_open,
  /// \brief The file changed size or could not be fully read.
  failed_to_read,
  /// \brief The file exceeds the 4 GiB limit representable by 32-bit spans.
  too_large,
};

/// \brief Returns a short human-readable description of an `io_error`.
///
/// \param error The error to describe.
/// \returns A stable string such as `"file not found"`. Never empty.
constexpr std::string_view to_string(io_error error) noexcept {
  switch (error) {
  case io_error::not_found:
    return "file not found";
  case io_error::not_orchard_file:
    return "not an Orchard file";
  case io_error::failed_to_open:
    return "failed to open file";
  case io_error::failed_to_read:
    return "failed to read file";
  case io_error::too_large:
    return "file is too large";
  }

  return "unknown error";
}

/// \brief Whether `path` names an `.orchard` file for loading purposes.
///
/// The extension must be exactly `.orchard` (case-sensitive, matching
/// filesystem semantics on case-sensitive platforms). Used by
/// `load_path()`, `load_schema()`, and `load()`; anything else reports
/// `io_error::not_orchard_file`.
[[nodiscard]] inline bool is_orchard_path(const file_path &path) noexcept {
  return path.extension() == ".orchard";
}

/// \brief Reads an entire file into memory as text.
///
/// The file is opened in binary mode and returned verbatim (no newline
/// translation).
///
/// \param path File to read.
/// \returns The file contents on success, or the `io_error` describing the
///   failure. Fails with `io_error::not_found` when the path does not exist,
///   `io_error::failed_to_open` when it is not a regular readable file, and
///   `io_error::too_large` when it exceeds 4 GiB.
[[nodiscard]] std::expected<std::string, io_error>
read_text_file(const file_path &path);

} // namespace orchard::dot
