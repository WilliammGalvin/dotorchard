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

/// \file convert.hpp
/// \brief Typed conversion between `value` and C++ types.
///
/// The central entry points are `from_value<T>(v)` (first error only) and
/// `from_value_all<T>(v)` (all errors aggregated into a `diagnostics`
/// vector). Built-in overloads cover `value`, `bool`, `std::string`,
/// bounded integers, floating point (ints promote), `std::vector<T>`,
/// `std::optional<T>`, and `std::map<std::string, T>`.
///
/// Custom structs add an overload found by ADL, usually written with
/// `table_reader`:
/// \code
/// struct target_cfg { std::string cpu; std::vector<std::string> flags; };
/// convert_result<target_cfg> from_value(tag<target_cfg>, const value &v) {
///   table_reader reader(v);
///   target_cfg cfg;
///   reader.required("cpu", cfg.cpu).optional("flags", cfg.flags);
///   return reader.finish(std::move(cfg));
/// }
/// \endcode
/// Use `reader.finish_all()` / `from_value_all<T>` to collect every error
/// instead of stopping at the first. `to_value()` / `table_builder` convert
/// back from C++ types to `value` for writing.
namespace orchard::dot {

/// \brief Tag used to select a `from_value` overload for `T`.
///
/// Custom types overload `from_value(tag<T>, const value&)`; the single
/// argument `from_value<T>(v)` forwards to it. Pass by value (it is empty).
template <class T> struct tag {};

/// \brief Conversion result that stops at the first error.
///
/// Holds either the converted `T` or one `diagnostic`.
template <class T> using convert_result = std::expected<T, diagnostic>;

/// \brief Conversion result that aggregates every error.
///
/// Holds either the converted `T` or all `diagnostics` found (for example
/// by `table_reader::finish_all()` or `from_value_all<T>`).
template <class T>
using convert_result_all = std::expected<T, diagnostics>;

/// \brief Converts `v` to `T`, stopping at the first error.
///
/// Dispatches to the `from_value(tag<T>{}, v)` overload found by ADL, so
/// custom structs participate automatically. Built-ins are provided in this
/// header; `orchard-dot-gen` emits overloads for schema-generated structs.
///
/// \tparam T Destination type.
/// \param v Source value (its span is used for error locations).
/// \returns The converted value, or the first conversion `diagnostic`.
template <class T> [[nodiscard]] convert_result<T> from_value(const value &v);

/// \brief Converts `v` to `T`, aggregating all errors.
///
/// The default implementation wraps `from_value<T>(v)` in a one-element
/// vector; `table_reader`-based overloads and generated code override the
/// `tag<T>` overload to return multiple errors.
///
/// \tparam T Destination type.
/// \param v Source value.
/// \returns The converted value, or every conversion error found.
template <class T>
[[nodiscard]] convert_result_all<T> from_value_all(const value &v);

/// \brief Aggregating overload selected by `tag<T>`.
///
/// Custom types that want multi-error conversion overload this instead of
/// (or in addition to) the single-error form and implement it with
/// `table_reader::finish_all()`.
///
/// \tparam T Destination type.
/// \param v Source value.
/// \returns The converted value, or all conversion errors.
template <class T>
[[nodiscard]] convert_result_all<T> from_value_all(tag<T>, const value &v);

/// \brief Builds a `type_mismatch` error for `v` ("expected X, found Y").
///
/// \param expected The type the caller wanted.
/// \param got The offending value (its kind and span are used).
/// \returns A `diagnostic` pointing at `got.span()`.
[[nodiscard]] inline diagnostic mismatch_error(value_type expected,
                                               const value &got) {
  return make_error(diag_code::type_mismatch, got.span(),
                    "expected " + std::string(type_name(expected)) +
                        ", found " + std::string(type_name(got.kind())));
}

namespace detail {

/// \brief Concept for integer destinations excluding `bool` and char types.
///
/// `char`, `wchar_t`, `char8_t/16_t/32_t`, and `bool` are excluded because
/// their conversions are almost always mistakes; cast explicitly instead.
template <class I>
concept int_like =
    std::integral<I> && !std::same_as<I, bool> && !std::same_as<I, char> &&
    !std::same_as<I, wchar_t> && !std::same_as<I, char8_t> &&
    !std::same_as<I, char16_t> && !std::same_as<I, char32_t>;

/// \brief Returns the printable `"min..max"` range of integer type `I`.
///
/// Used in `out_of_range` messages when a document integer does not fit `I`.
template <class I> std::string range_text() {
  using lim = std::numeric_limits<I>;
  if constexpr (std::is_signed_v<I>)
    return std::to_string(static_cast<long long>(lim::min())) + ".." +
           std::to_string(static_cast<long long>(lim::max()));
  else
    return std::to_string(static_cast<unsigned long long>(lim::min())) + ".." +
           std::to_string(static_cast<unsigned long long>(lim::max()));
}

/// \brief Narrows a span to its first byte for tighter error underlines.
///
/// Spans without a file pass through unchanged.
inline source_span open_span(source_span s) {
  return s.has_file() ? source_span{s.file, s.begin, s.begin + 1} : s;
}

} // namespace detail

/// \brief Identity conversion: returns `v` unchanged.
///
/// \param v Source value.
/// \returns A copy of `v` (including its span).
inline convert_result<value> from_value(tag<value>, const value &v) {
  return v;
}

/// \brief Converts a boolean value; fails with `type_mismatch` otherwise.
///
/// \param v Source value.
/// \returns The stored bool.
inline convert_result<bool> from_value(tag<bool>, const value &v) {
  if (const auto *b = v.as_bool())
    return *b;

  return std::unexpected(mismatch_error(value_type::boolean, v));
}

/// \brief Converts a string value; fails with `type_mismatch` otherwise.
///
/// \param v Source value.
/// \returns A copy of the stored string.
inline convert_result<std::string> from_value(tag<std::string>,
                                              const value &v) {
  if (const auto *s = v.as_string())
    return *s;

  return std::unexpected(mismatch_error(value_type::string, v));
}

/// \brief Converts an integer value with range checking.
///
/// The source must be an integer (`float` never converts to int). When the
/// stored `int64` does not fit `I`, fails with `diag_code::out_of_range`
/// naming the destination range.
///
/// \tparam I Destination integer type (`int_like`).
/// \param v Source value.
/// \returns The value narrowed to `I`.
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

/// \brief Converts a float value; integers promote.
///
/// Accepts a float directly, or an integer widened with `static_cast`.
/// Anything else fails with `type_mismatch` for `floating`.
///
/// \tparam F Destination floating-point type.
/// \param v Source value.
/// \returns The value as `F`.
template <std::floating_point F>
convert_result<F> from_value(tag<F>, const value &v) {
  if (const auto *d = v.as_float())
    return static_cast<F>(*d);

  if (const auto *n = v.as_int())
    return static_cast<F>(*n);

  return std::unexpected(mismatch_error(value_type::floating, v));
}

/// \brief Converts a list element-wise; fails fast on the first bad item.
///
/// \tparam T Element type (converted with `from_value<T>`).
/// \param v Source value; must be a list.
/// \returns The converted vector, or the first element error.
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

/// \brief Converts an optional: applies `from_value<T>` to the value itself.
///
/// Note this is used for `table_reader::optional(key, T&)` semantics (a
/// present key converts as `T`); the `std::optional<T>` overload below is
/// for whole-value optionals.
///
/// \tparam T Contained type.
/// \param v Source value.
/// \returns `std::optional<T>` holding the converted value.
template <class T>
convert_result<std::optional<T>> from_value(tag<std::optional<T>>,
                                            const value &v) {
  auto r = from_value(tag<T>{}, v);
  if (!r)
    return std::unexpected(std::move(r.error()));

  return std::optional<T>(std::move(*r));
}

/// \brief Converts a table into a map by converting each member value.
///
/// Keys are preserved verbatim. Fails fast on the first bad member.
///
/// \tparam T Member value type.
/// \param v Source value; must be a table.
/// \returns The converted map, or the first member error.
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

/// \brief Entry point: converts `v` to `T` via the `tag<T>` overload.
///
/// \tparam T Destination type; custom types provide
///   `from_value(tag<T>, const value&)` reachable by ADL.
/// \param v Source value.
/// \returns The converted value, or the first error.
template <class T> convert_result<T> from_value(const value &v) {
  return from_value(tag<T>{}, v);
}

/// \brief Entry point: converts `v` to `T`, wrapping one error by default.
///
/// Custom multi-error overloads specialize `from_value_all(tag<T>, v)`.
/// The generic single-error path is preserved for all other types.
///
/// \tparam T Destination type.
/// \param v Source value.
/// \returns The converted value, or all errors (one, by default).
template <class T>
convert_result_all<T> from_value_all(tag<T>, const value &v) {
  auto result = from_value(tag<T>{}, v);
  if (!result)
    return std::unexpected(diagnostics{std::move(result.error())});

  return std::move(*result);
}

/// \brief Entry point: converts `v` to `T`, aggregating errors.
///
/// Forwards to `from_value_all(tag<T>{}, v)`.
///
/// \tparam T Destination type.
/// \param v Source value.
template <class T>
convert_result_all<T> from_value_all(const value &v) {
  return from_value_all(tag<T>{}, v);
}

/// \brief Identity `to_value`: returns `v` unchanged.
[[nodiscard]] inline value to_value(const value &v) { return v; }

/// \brief Copies a table into a table `value`.
[[nodiscard]] inline value to_value(const table &tbl) { return value(tbl); }

/// \brief Stores a bool as a boolean `value`.
template <class T>
  requires std::same_as<T, bool>
[[nodiscard]] value to_value(T b) {
  return value(b);
}

/// \brief Stores an integer as an integer `value` (64-bit).
///
/// 64-bit unsigned values are statically rejected: they may not fit in
/// `int64_t`, so callers must cast to a signed or smaller type explicitly.
///
/// \tparam I Source integer type (`int_like`).
template <detail::int_like I> [[nodiscard]] value to_value(I v) {
  static_assert(std::is_signed_v<I> || sizeof(I) < sizeof(std::int64_t),
                "64-bit unsigned values can exceed int64t; cast to a signed or "
                "smaller type first");
  return value(static_cast<std::int64_t>(v));
}

/// \brief Stores a float as a floating `value` (`double`).
template <std::floating_point F> [[nodiscard]] value to_value(F v) {
  return value(static_cast<double>(v));
}

/// \brief Copies a string into a string `value`.
[[nodiscard]] inline value to_value(const std::string &s) { return value(s); }

/// \brief Copies a string view's contents into a string `value`.
[[nodiscard]] inline value to_value(std::string_view s) { return value(s); }

/// \brief Copies a C string's contents into a string `value`.
[[nodiscard]] inline value to_value(const char *s) { return value(s); }

/// \brief Converts each item and stores the results as a list `value`.
template <class T> [[nodiscard]] value to_value(const std::vector<T> &items) {
  value_list out;
  out.reserve(items.size());
  for (const auto &item : items)
    out.push_back(to_value(item));

  return value(std::move(out));
}

/// \brief Converts each mapped value and stores the results as a table `value`.
///
/// Insertion order follows the (sorted) map order.
template <class T>
[[nodiscard]] value to_value(const std::map<std::string, T> &m) {
  table tbl;
  for (const auto &[k, v] : m)
    tbl.set(k, to_value(v));

  return value(std::move(tbl));
}

/// \brief Helper for writing `from_value` overloads for struct-like tables.
///
/// A reader is constructed from the table value, fields are pulled with
/// `required()` / `optional()`, then `finish()` (first error) or
/// `finish_all()` (every error) produces the final result. Unknown keys
/// are rejected unless `allow_unknown()` was called — mirroring schema
/// validation.
///
/// Example:
/// \code
/// convert_result<cfg> from_value(tag<cfg>, const value &v) {
///   table_reader r(v);
///   cfg out;
///   r.required("name", out.name);
///   r.optional("opt_level", out.opt_level);
///   return r.finish(std::move(out));
/// }
/// \endcode
class table_reader {
public:
  /// \brief Starts reading `v`, which should be a table.
  ///
  /// When `v` is not a table a `type_mismatch` error is recorded up front
  /// and every `required()` / `optional()` becomes a no-op.
  ///
  /// \param v Value to read fields from (spans are used for errors).
  explicit table_reader(const value &v)
      : _span(v.span()), _table(v.as_table()) {
    if (!_table)
      _errors.push_back(mismatch_error(value_type::table, v));
  }

  /// \brief Accepts undeclared keys instead of reporting `unknown_key`.
  ///
  /// Mirrors the schema `allow_unknown` flag for hand-written models.
  /// \returns `*this` for chaining.
  table_reader &allow_unknown() noexcept {
    _allow_unknown = true;
    return *this;
  }

  /// \brief Reads a key that must be present and convertible to `T`.
  ///
  /// Records `missing_key` when absent, or the conversion error when the
  /// stored value does not convert. `out` is left untouched on failure.
  ///
  /// \tparam T Field type (converted with `from_value<T>`).
  /// \param key Key to look up.
  /// \param out Destination written on success.
  /// \returns `*this` for chaining.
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

  /// \brief Reads an optional key into a plain (non-optional) destination.
  ///
  /// When the key is absent nothing happens and `out` keeps its default;
  /// when present the value must convert to `T`.
  ///
  /// \tparam T Field type.
  /// \param key Key to look up.
  /// \param out Destination written only when the key is present.
  /// \returns `*this` for chaining.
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

  /// \brief Reads an optional key into `std::optional<T>`.
  ///
  /// Absent keys reset `out` to null; present keys must convert to `T`.
  ///
  /// \tparam T Contained type.
  /// \param key Key to look up.
  /// \param out Destination: null when absent, engaged when present.
  /// \returns `*this` for chaining.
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

  /// \brief Completes the conversion, returning the first error if any.
  ///
  /// Unknown (never requested) keys produce `unknown_key` unless
  /// `allow_unknown()` was called.
  ///
  /// \tparam T Model type being built.
  /// \param out The fully populated model to return on success.
  /// \returns `out` on success, or the first accumulated error.
  template <class T> convert_result<T> finish(T out) {
    if (!_errors.empty())
      return std::unexpected(std::move(_errors.front()));

    diagnostics unknown;
    _collect_unknown(unknown);
    if (!unknown.empty())
      return std::unexpected(std::move(unknown.front()));

    return out;
  }

  /// \brief Completes the conversion, returning every error if any.
  ///
  /// Unlike `finish()`, field errors and all `unknown_key` errors are
  /// aggregated into one vector, suitable for `from_value_all<T>`.
  ///
  /// \tparam T Model type being built.
  /// \param out The fully populated model to return on success.
  /// \returns `out` on success, or all accumulated errors.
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

/// \brief Helper for building table `value`s from C++ data.
///
/// Each `set()` converts its argument with `to_value()` and stores it;
/// `std::optional` members are skipped when null. `build()` produces the
/// final `value` holding the table.
///
/// Example:
/// \code
/// value v = table_builder{}.set("name", cfg.name)
///                              .set("flags", cfg.flags)
///                              .build();
/// \endcode
class table_builder {
public:
  /// \brief Stores `to_value(x)` under `key` (insert or overwrite).
  ///
  /// \tparam T Member type convertible with `to_value()`.
  /// \param key Key to store.
  /// \param x Value to convert and store.
  /// \returns `*this` for chaining.
  template <class T> table_builder &set(std::string key, const T &x) {
    _table.set(std::move(key), to_value(x));
    return *this;
  }

  /// \brief Stores `to_value(*x)` under `key`, or nothing when null.
  ///
  /// \tparam T Contained type.
  /// \param key Key to store.
  /// \param x Optional to store when engaged.
  /// \returns `*this` for chaining.
  template <class T>
  table_builder &set(std::string key, const std::optional<T> &x) {
    if (x)
      set(std::move(key), *x);

    return *this;
  }

  /// \brief Produces the built table as a `value`.
  [[nodiscard]] value build() { return value(std::move(_table)); }

private:
  table _table;
};

} // namespace orchard::dot
