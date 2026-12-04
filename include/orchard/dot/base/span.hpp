#pragma once

#include <cstdint>

/// \file span.hpp
/// \brief Source locations: file ids and byte-offset spans.
///
/// Spans identify a half-open byte range `[begin, end)` inside one source
/// file. Values, table keys, tokens, and diagnostics all carry a
/// `source_span` so errors can be rendered with file/line/column
/// information via `source_map` and `render()`.
///
/// The text backing a span is owned by `source_file`/`source_map`; a map
/// must outlive any value or diagnostic that refers to it.
namespace orchard::dot {

/// \brief Opaque index of a file inside a `source_map`.
///
/// Each call to `source_map::add()` / `source_map::add_file()` assigns the
/// next id. Spans store this id to identify which file they belong to.
using file_id = std::uint32_t;

/// \brief Sentinel file id meaning "no file".
///
/// Spans without a file (for example synthesized values built with
/// `table_builder`, or I/O failures) use this id. `source_span::has_file()`
/// returns false for it, and diagnostic rendering omits the `file:line:col`
/// prefix for such spans.
inline constexpr file_id no_file = ~file_id{0};

/// \brief Half-open byte range `[begin, end)` within one source file.
///
/// Offsets are byte indices into the file text (which must be ≤ 4 GiB so
/// they fit in 32 bits). An empty range (`begin == end`) points at a single
/// position, for example the location where a token was expected.
struct source_span {
  /// \brief Owning file, or `no_file` when the span is synthetic.
  file_id file{no_file};
  /// \brief Byte offset of the first covered byte.
  std::uint32_t begin{0};
  /// \brief One past the last covered byte.
  std::uint32_t end{0};

  /// \brief Returns true when the span refers to a real file in a `source_map`.
  [[nodiscard]] constexpr bool has_file() const noexcept {
    return file != no_file;
  }

  /// \brief Returns the covered length in bytes (`end - begin`).
  [[nodiscard]] constexpr std::uint32_t size() const noexcept {
    return end - begin;
  }

  /// \brief Compares two spans for equality (file and both offsets).
  friend constexpr bool operator==(const source_span &,
                                    const source_span &) = default;
};

/// \brief Empty span with no file; the default for synthesized values.
///
/// Useful as an explicit placeholder when a span is required but no source
/// location exists (e.g. program-built values that were never parsed).
inline constexpr source_span no_span{};

} // namespace orchard::dot
