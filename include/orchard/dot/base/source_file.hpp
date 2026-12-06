#pragma once

#include <cstdint>
#include <deque>
#include <expected>
#include <orchard/dot/base/file_io.hpp>
#include <orchard/dot/base/span.hpp>
#include <string>
#include <string_view>
#include <vector>

/// \file source_file.hpp
/// \brief Owned source text plus the `source_map` that hands out `file_id`s.
///
/// A `source_file` owns one file's name and text and answers line/column
/// and slicing queries. A `source_map` owns a sequence of files and assigns
/// each a dense `file_id` used by `source_span`.
///
/// Lifetime rule: a `source_map` must outlive every `value`, `token`, and
/// `diagnostic` that refers to its files, because spans are byte offsets
/// into the map's text.
namespace orchard::dot {

/// \brief 1-based line/column position within a source file.
///
/// Returned by `source_file::locate()`. Both fields start at 1, matching
/// the `file:line:column` rendering used by diagnostics.
struct line_col {
  /// \brief 1-based line number.
  std::uint32_t line;
  /// \brief 1-based column number (byte offset within the line + 1).
  std::uint32_t column;
};

/// \brief One named, owned source text with line-index support.
///
/// Constructed by `source_map::add()` / `source_map::add_file()`; not
/// typically created directly. Text is limited to 4 GiB so that 32-bit
/// `source_span` offsets always suffice; larger inputs throw
/// `std::length_error`.
///
/// Non-copyable and non-movable because `std::string_view`s (tokens, slices)
/// may point into its text.
class source_file {
public:
  /// \brief Byte offset type used for `locate()` and `slice()`.
  using text_index = std::uint32_t;

  /// \brief Takes ownership of a display name and the file text.
  ///
  /// \param name Display name used in diagnostics (usually the file path).
  /// \param text Full file contents, stored verbatim.
  /// \throws std::length_error When `text` exceeds 4 GiB.
  source_file(std::string name, std::string text);

  source_file(const source_file&) = delete;
  source_file& operator=(const source_file&) = delete;
  source_file(source_file&&) = delete;
  source_file& operator=(source_file&&) = delete;

  /// \brief Returns the display name given at construction.
  [[nodiscard]] std::string_view name() const noexcept { return _name; }
  /// \brief Returns the full owned file text.
  [[nodiscard]] std::string_view text() const noexcept { return _text; }
  /// \brief Returns the text length in bytes.
  [[nodiscard]] std::size_t size() const noexcept { return _text.size(); }
  /// \brief Returns the number of lines (at least 1, even for empty text).
  [[nodiscard]] std::size_t line_count() const noexcept {
    return _line_starts.size();
  }

  /// \brief Converts a byte offset to a 1-based line/column.
  ///
  /// Offsets past the end are clamped to the end of the file, so this never
  /// fails.
  ///
  /// \param offset Byte offset into `text()`.
  /// \returns The corresponding line and column.
  [[nodiscard]] line_col locate(text_index offset) const noexcept;

  /// \brief Returns the text of one 1-based line without its terminator.
  ///
  /// A trailing `\r` (CRLF files) is stripped.
  ///
  /// \param line 1-based line number.
  /// \returns The line contents, or empty when `line` is 0 or past the end.
  [[nodiscard]] std::string_view line_text(std::uint32_t line) const noexcept;

  /// \brief Returns the half-open byte range `[begin, end)`, clamped to the
  /// file.
  ///
  /// \param begin Start offset; clamped to the file size.
  /// \param end End offset; clamped to `[begin, size]`.
  [[nodiscard]] std::string_view slice(text_index begin,
                                       text_index end) const noexcept;

  /// \brief Returns the text covered by `span`, clamped to the file.
  ///
  /// The span's file id is ignored; the caller must have selected the right
  /// `source_file` (typically `map.get(span.file)`).
  [[nodiscard]] std::string_view slice(source_span span) const noexcept {
    return slice(span.begin, span.end);
  }

private:
  std::string _name;
  std::string _text;
  std::vector<text_index> _line_starts;
};

/// \brief Owner of all loaded sources; hands out stable `file_id`s.
///
/// A map starts empty. `add()` stores in-memory text, `add_file()` reads a
/// file from disk, and `get()` retrieves a file by the id either returned.
/// Ids are dense indices (`0, 1, ...`) matching the order files were added.
///
/// The map is backed by a `std::deque` so references returned by `get()`
/// stay valid as more files are added.
class source_map {
public:
  /// \brief Stores in-memory text under `name` and returns its new id.
  ///
  /// \param name Display name recorded for diagnostics.
  /// \param text File contents to take ownership of.
  /// \returns The new `file_id`, or `io_error::too_large` when the text
  ///   exceeds 4 GiB or the id space is exhausted.
  [[nodiscard]] std::expected<file_id, io_error> add(std::string name,
                                                     std::string text);

  /// \brief Reads `path` from disk, stores it, and returns its new id.
  ///
  /// The stored display name is `path.string()`.
  ///
  /// \param path File to read with `read_text_file()`.
  /// \returns The new `file_id`, or the underlying `io_error` on failure.
  [[nodiscard]] std::expected<file_id, io_error>
  add_file(const file_path& path);

  /// \brief Returns the file previously stored under `id`.
  ///
  /// \param id Id returned by `add()` / `add_file()`.
  /// \pre `id < size()`. Passing an unknown id is undefined behaviour
  ///   (`std::deque::at` throws `std::out_of_range` in practice).
  [[nodiscard]] const source_file& get(file_id id) const {
    return _files.at(id);
  }

  /// \brief Returns the number of files stored in the map.
  [[nodiscard]] std::size_t size() const noexcept { return _files.size(); }

private:
  std::deque<source_file> _files;
};

} // namespace orchard::dot
