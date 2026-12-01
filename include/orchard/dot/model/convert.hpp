#pragma once

#include <algorithm>
#include <concepts>
#include <expected>
#include <limits>
#include <map>
#include <optional>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/base/span.hpp>
#include <orchard/dot/model/value.hpp>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace orchard::dot {

template <class T> struct tag {};

template <class T> using convert_result = std::expected<T, diagnostic>;

template <class T>
using convert_result_all = std::expected<T, diagnostics>;

template <class T> [[nodiscard]] convert_result<T> from_value(const value &v);

template <class T>
[[nodiscard]] convert_result_all<T> from_value_all(const value &v);

template <class T>
[[nodiscard]] convert_result_all<T> from_value_all(tag<T>, const value &v);

[[nodiscard]] inline diagnostic mismatch_error(value_type expected,
                                               const value &got) {
  return make_error(diag_code::type_mismatch, got.span(),
                    "expected " + std::string(type_name(expected)) +
                        ", found " + std::string(type_name(got.kind())));
}

namespace detail {

template <class I>
concept int_like =
    std::integral<I> && !std::same_as<I, bool> && !std::same_as<I, char> &&
    !std::same_as<I, wchar_t> && !std::same_as<I, char8_t> &&
    !std::same_as<I, char16_t> && !std::same_as<I, char32_t>;

template <class I> std::string range_text() {
  using lim = std::numeric_limits<I>;
  if constexpr (std::is_signed_v<I>)
    return std::to_string(static_cast<long long>(lim::min())) + ".." +
           std::to_string(static_cast<long long>(lim::max()));
  else
    return std::to_string(static_cast<unsigned long long>(lim::min())) + ".." +
           std::to_string(static_cast<unsigned long long>(lim::max()));
}

inline source_span open_span(source_span s) {
  return s.has_file() ? source_span{s.file, s.begin, s.begin + 1} : s;
}

} // namespace detail

inline convert_result<value> from_value(tag<value>, const value &v) {
  return v;
}

inline convert_result<bool> from_value(tag<bool>, const value &v) {
  if (const auto *b = v.as_bool())
    return *b;

  return std::unexpected(mismatch_error(value_type::boolean, v));
}

inline convert_result<std::string> from_value(tag<std::string>,
                                              const value &v) {
  if (const auto *s = v.as_string())
    return *s;

  return std::unexpected(mismatch_error(value_type::string, v));
}

template <detail::int_like I>
convert_result<I> from_value(tag<I>, const value &v) {
  const auto *n = v.as_int();
  if (!n)
    return std::unexpected(mismatch_error(value_type::integer, v));

  if (!std::in_range<I>(*n))
    return std::unexpected(make_error(diag_code::out_of_range, v.span(),
                                      "integer " + std::to_string(*n) +
                                          " is outside " +
                                          detail::range_text<I>()));

  return static_cast<I>(*n);
}

template <std::floating_point F>
convert_result<F> from_value(tag<F>, const value &v) {
  if (const auto *d = v.as_float())
    return static_cast<F>(*d);

  if (const auto *n = v.as_int())
    return static_cast<F>(*n);

  return std::unexpected(mismatch_error(value_type::floating, v));
}

template <class T>
convert_result<std::vector<T>> from_value(tag<std::vector<T>>, const value &v) {
  const auto *lst = v.as_list();
  if (!lst)
    return std::unexpected(mismatch_error(value_type::list, v));

  std::vector<T> out;
  out.reserve(lst->size());
  for (const auto &item : *lst) {
    auto r = from_value(tag<T>{}, item);
    if (!r)
      return std::unexpected(std::move(r.error()));

    out.push_back(std::move(*r));
  }

  return out;
}

template <class T>
convert_result<std::optional<T>> from_value(tag<std::optional<T>>,
                                            const value &v) {
  auto r = from_value(tag<T>{}, v);
  if (!r)
    return std::unexpected(std::move(r.error()));

  return std::optional<T>(std::move(*r));
}

template <class T>
convert_result<std::map<std::string, T>>
from_value(tag<std::map<std::string, T>>, const value &v) {
  const auto *tbl = v.as_table();
  if (!tbl)
    return std::unexpected(mismatch_error(value_type::table, v));

  std::map<std::string, T> out;
  for (const auto &entry : *tbl) {
    auto r = from_value(tag<T>{}, entry.val);
    if (!r)
      return std::unexpected(std::move(r.error()));

    out.emplace(entry.key, std::move(*r));
  }

  return out;
}

template <class T> convert_result<T> from_value(const value &v) {
  return from_value(tag<T>{}, v);
}

template <class T>
convert_result_all<T> from_value_all(tag<T>, const value &v) {
  auto result = from_value(tag<T>{}, v);
  if (!result)
    return std::unexpected(diagnostics{std::move(result.error())});

  return std::move(*result);
}

template <class T>
convert_result_all<T> from_value_all(const value &v) {
  return from_value_all(tag<T>{}, v);
}

[[nodiscard]] inline value to_value(const value &v) { return v; }

[[nodiscard]] inline value to_value(const table &tbl) { return value(tbl); }

template <class T>
  requires std::same_as<T, bool>
[[nodiscard]] value to_value(T b) {
  return value(b);
}

template <detail::int_like I> [[nodiscard]] value to_value(I v) {
  static_assert(std::is_signed_v<I> || sizeof(I) < sizeof(std::int64_t),
                "64-bit unsigned values can exceed int64t; cast to a signed or "
                "smaller type first");
  return value(static_cast<std::int64_t>(v));
}

template <std::floating_point F> [[nodiscard]] value to_value(F v) {
  return value(static_cast<double>(v));
}

[[nodiscard]] inline value to_value(const std::string &s) { return value(s); }

[[nodiscard]] inline value to_value(std::string_view s) { return value(s); }

[[nodiscard]] inline value to_value(const char *s) { return value(s); }

template <class T> [[nodiscard]] value to_value(const std::vector<T> &items) {
  value_list out;
  out.reserve(items.size());
  for (const auto &item : items)
    out.push_back(to_value(item));

  return value(std::move(out));
}

template <class T>
[[nodiscard]] value to_value(const std::map<std::string, T> &m) {
  table tbl;
  for (const auto &[k, v] : m)
    tbl.set(k, to_value(v));

  return value(std::move(tbl));
}

class table_reader {
public:
  explicit table_reader(const value &v)
      : _span(v.span()), _table(v.as_table()) {
    if (!_table)
      _errors.push_back(mismatch_error(value_type::table, v));
  }

  table_reader &allow_unknown() noexcept {
    _allow_unknown = true;
    return *this;
  }

  template <class T>
  table_reader &required(std::string_view key, T &out) {
    _seen.emplace_back(key);
    if (!_table)
      return *this;

    const value *v = _table->get(key);
    if (!v) {
      _errors.push_back(make_error(
          diag_code::missing_key, _span,
          "missing required key '" + std::string(key) + "'"));
      return *this;
    }

    auto result = from_value(tag<T>{}, *v);
    if (!result) {
      _errors.push_back(std::move(result.error()));
      return *this;
    }

    out = std::move(*result);
    return *this;
  }

  template <class T>
  table_reader &optional(std::string_view key, T &out) {
    _seen.emplace_back(key);
    if (!_table)
      return *this;

    const value *v = _table->get(key);
    if (!v)
      return *this;

    auto result = from_value(tag<T>{}, *v);
    if (!result) {
      _errors.push_back(std::move(result.error()));
      return *this;
    }

    out = std::move(*result);
    return *this;
  }

  template <class T>
  table_reader &optional(std::string_view key, std::optional<T> &out) {
    _seen.emplace_back(key);
    if (!_table)
      return *this;

    const value *v = _table->get(key);
    if (!v) {
      out.reset();
      return *this;
    }

    auto result = from_value(tag<T>{}, *v);
    if (!result) {
      _errors.push_back(std::move(result.error()));
      return *this;
    }

    out = std::move(*result);
    return *this;
  }

  template <class T> convert_result<T> finish(T out) {
    if (!_errors.empty())
      return std::unexpected(std::move(_errors.front()));

    diagnostics unknown;
    _collect_unknown(unknown);
    if (!unknown.empty())
      return std::unexpected(std::move(unknown.front()));

    return out;
  }

  template <class T> convert_result_all<T> finish_all(T out) {
    diagnostics all = _errors;
    _collect_unknown(all);
    if (!all.empty())
      return std::unexpected(std::move(all));

    return out;
  }

private:
  source_span _span;
  const table *_table;
  diagnostics _errors;
  std::vector<std::string> _seen;
  bool _allow_unknown{false};

  void _collect_unknown(diagnostics &out) const {
    if (_allow_unknown || !_table)
      return;

    for (const auto &entry : *_table) {
      if (std::ranges::find(_seen, entry.key) == _seen.end()) {
        const source_span span =
            entry.key_span.has_file() ? entry.key_span : _span;
        out.push_back(make_error(diag_code::unknown_key, span,
                                 "unknown key '" + entry.key + "'"));
      }
    }
  }
};

class table_builder {
public:
  template <class T> table_builder &set(std::string key, const T &x) {
    _table.set(std::move(key), to_value(x));
    return *this;
  }

  template <class T>
  table_builder &set(std::string key, const std::optional<T> &x) {
    if (x)
      set(std::move(key), *x);

    return *this;
  }

  [[nodiscard]] value build() { return value(std::move(_table)); }

private:
  table _table;
};

} // namespace orchard::dot
