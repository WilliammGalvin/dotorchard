#pragma once

#include <expected>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/base/file_io.hpp>
#include <orchard/dot/base/source_file.hpp>
#include <orchard/dot/model/convert.hpp>
#include <orchard/dot/model/value.hpp>
#include <string>
#include <utility>

namespace orchard::dot {

[[nodiscard]] std::expected<value, diagnostic>
parse_source(const source_map &map, file_id id);

[[nodiscard]] std::expected<value, diagnostic>
parse_string(source_map &map, std::string name, std::string text);

[[nodiscard]] std::expected<value, diagnostic> load_path(source_map &map,
                                                         const file_path &path);

template <class T>
[[nodiscard]] convert_result<T> parse_as(source_map &map, std::string name,
                                         std::string text) {
  auto doc = parse_string(map, std::move(name), std::move(text));
  if (!doc)
    return std::unexpected(std::move(doc.error()));

  return from_value<T>(*doc);
}

template <class T>
[[nodiscard]] convert_result<T> load_as(source_map &map,
                                        const file_path &path) {
  auto doc = load_path(map, path);
  if (!doc)
    return std::unexpected(std::move(doc.error()));

  return from_value<T>(*doc);
}

} // namespace orchard::dot
