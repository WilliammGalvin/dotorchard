#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <orchard/dot/base/span.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

/// \file value.hpp
/// \brief The data model: `value`, `table`, `entry`, and `value_type`.
///
/// Parsing produces a `value` tree; writing consumes one; validation and
/// typed conversion (`from_value<T>` / `table_reader`) read from one. A
/// `value` holds one of six alternatives (bool, int64, double, string,
/// list, table) plus the `source_span` it was parsed from.
///
/// The default `value` is an empty table, so `value{}` is immediately
/// writable. `table` preserves insertion order and rejects duplicate keys
/// on `insert()` (but `set()` overwrites).
///
/// \note `value::kind()` maps directly to the variant index: do not reorder
///   the `storage` alternatives.
namespace orchard::dot {

class value;
struct entry;

/// \brief Ordered list of values; the payload of a list `value`.
///
/// Example: `features = ["foo", "bar"];` stores a `value_list` of two
/// string values.
using value_list = std::vector<value>;

/// \brief The dynamic type of a `value`.
///
/// Mirrors the format's six types. `kind()` returns this; `type_name()`
/// returns its printable name. Note that `integer` and `floating` are
/// distinct: `1` and `1.0` never compare equal and never validate as each
/// other (except under a schema `number` field).
enum class value_type : std::uint8_t {
  /// \brief `true` / `false`.
  boolean,
  /// \brief 64-bit signed integer.
  integer,
  /// \brief 64-bit floating point (`double`).
  floating,
  /// \brief UTF-8 string.
  string,
  /// \brief Ordered list of values.
  list,
  /// \brief Ordered map of string keys to values.
  table,
};

/// \brief Insertion-ordered string-to-value map; the document/table payload.
///
/// Tables preserve the order keys were written in and iterate in that
/// order. `insert()` fails on duplicates (the parser reports
/// `diag_code::duplicate_key`); `set()` inserts or overwrites, making it
/// the convenient builder API:
/// \code
/// value cfg = table{}.set("name", "cherry").set("opt_level", 2);
/// \endcode
class table {
public:
  /// \brief Underlying ordered storage.
  using container = std::vector<entry>;
  /// \brief Mutable iteration over entries in insertion order.
  using iterator = container::iterator;
  /// \brief Read-only iteration over entries in insertion order.
  using const_iterator = container::const_iterator;

  /// \brief Result of `insert()`: where the entry lives and whether it was new.
  struct insert_result {
    /// \brief Pointer to the existing or newly inserted entry.
    entry *where;
    /// \brief True when the entry was inserted; false on duplicate key.
    bool inserted;
  };

  /// \brief Creates an empty table.
  table();
  ~table();

  table(const table &);
  table(table &&) noexcept;

  table &operator=(const table &);
  table &operator=(table &&) noexcept;

  /// \brief Inserts an entry, preserving order; rejects duplicate keys.
  ///
  /// \param e Entry to store (moved from).
  /// \returns `{&existing, false}` when `e.key` already exists, otherwise
  ///   `{&inserted, true}` pointing at the new back element.
  [[nodiscard]] insert_result insert(entry &&e);

  /// \brief Inserts or overwrites `key` (lvalue-table overload).
  ///
  /// \param key Key to store.
  /// \param v Value to associate with `key`.
  /// \returns `*this` for chaining.
  table &set(std::string key, value v) &;

  /// \brief Inserts or overwrites `key` (rvalue-table overload for chaining).
  ///
  /// Enables `table{}.set(...).set(...)` temporaries.
  ///
  /// \param key Key to store.
  /// \param v Value to associate with `key`.
  /// \returns The same table, moved, for further chaining.
  table &&set(std::string key, value v) &&;

  /// \brief Finds the entry for `key`, or null when absent.
  [[nodiscard]] entry *find(std::string_view key) noexcept;

  /// \brief Finds the entry for `key`, or null when absent (const overload).
  [[nodiscard]] const entry *find(std::string_view key) const noexcept;

  /// \brief Returns the value stored under `key`, or null when absent.
  [[nodiscard]] value *get(std::string_view key) noexcept;

  /// \brief Returns the value stored under `key`, or null when absent (const).
  [[nodiscard]] const value *get(std::string_view key) const noexcept;

  /// \brief Returns true when `key` is present in the table.
  [[nodiscard]] bool contains(std::string_view key) const noexcept {
    return find(key) != nullptr;
  }

  /// \brief Removes `key` from the table.
  ///
  /// \returns True when an entry was removed; false when `key` was absent.
  bool erase(std::string_view key);

  /// \brief Returns the number of entries.
  [[nodiscard]] std::size_t size() const noexcept;
  /// \brief Returns true when the table has no entries.
  [[nodiscard]] bool empty() const noexcept;
  /// \brief Mutable begin iterator (insertion order).
  [[nodiscard]] iterator begin() noexcept;
  /// \brief Mutable end iterator.
  [[nodiscard]] iterator end() noexcept;
  /// \brief Read-only begin iterator (insertion order).
  [[nodiscard]] const_iterator begin() const noexcept;
  /// \brief Read-only end iterator.
  [[nodiscard]] const_iterator end() const noexcept;

  /// \brief Deep equality: same keys, values, and order.
  friend bool operator==(const table &a, const table &b);

private:
  container _entries;
};

/// \brief A dynamically typed Orchard value with its source location.
///
/// A `value` is one of `bool`, `std::int64_t`, `double`, `std::string`,
/// `value_list`, or `table`, plus the span it was parsed from. Inspect with
/// `kind()`, extract with `as_*()` / `get_if<T>()`, and convert to C++
/// types with `from_value<T>()`.
///
/// Span note: `span()` points back into the owning `source_map`, which must
/// outlive the value. Program-built values carry `no_span` unless
/// `set_span()` / `with_span()` assigned one.
class value {
public:
  /// \brief Variant storage; alternative order matches `value_type`.
  ///
  /// Index 0 = bool, 1 = int64, 2 = double, 3 = string, 4 = list, 5 = table.
  /// Do not reorder.
  using storage =
      std::variant<bool, std::int64_t, double, std::string, value_list, table>;

  /// \brief Default value is an empty table (so documents default to `{ }`).
  value() : _data(std::in_place_type<table>) {}

  /// \brief Stores a boolean.
  value(bool v) noexcept : _data(v) {}

  /// \brief Stores any non-bool integral type as 64-bit signed.
  template <std::integral I>
    requires(!std::same_as<I, bool>)
  value(I v) noexcept : _data(static_cast<std::int64_t>(v)) {}

  /// \brief Stores a floating-point value as `double`.
  value(double v) noexcept : _data(v) {}

  /// \brief Stores a string (copies).
  value(std::string v) : _data(std::move(v)) {}

  /// \brief Stores a string view's contents.
  value(std::string_view v) : _data(std::string(v)) {}

  /// \brief Stores a C string's contents.
  value(const char *v) : _data(std::string(v)) {}

  /// \brief Stores a list of values.
  value(value_list v) : _data(std::move(v)) {}

  /// \brief Stores a table.
  value(table v) : _data(std::move(v)) {}

  // ----

  /// \brief Returns the dynamic type of the stored alternative.
  [[nodiscard]] value_type kind() const noexcept {
    return static_cast<value_type>(_data.index());
  }

  /// \brief Returns the source location the value was parsed from.
  ///
  /// Program-built values return `no_span` unless a span was assigned.
  [[nodiscard]] source_span span() const noexcept { return _span; }

  /// \brief Overwrites the stored source location.
  void set_span(source_span source) noexcept { _span = source; }

  /// \brief Returns a copy with `source` attached (builder-style chaining).
  [[nodiscard]] value with_span(source_span source) && {
    _span = source;
    return std::move(*this);
  }

  /// \brief Returns a pointer to the `T` alternative, or null (const).
  template <class T> [[nodiscard]] const T *get_if() const noexcept {
    return std::get_if<T>(&_data);
  }

  /// \brief Returns a pointer to the `T` alternative, or null.
  template <class T> [[nodiscard]] T *get_if() noexcept {
    return std::get_if<T>(&_data);
  }

  /// \brief Returns the bool payload, or null when not a boolean (const).
  [[nodiscard]] const bool *as_bool() const noexcept { return get_if<bool>(); }

  /// \brief Returns the bool payload, or null when not a boolean.
  [[nodiscard]] bool *as_bool() noexcept { return get_if<bool>(); }

  /// \brief Returns the integer payload, or null when not an integer (const).
  [[nodiscard]] const std::int64_t *as_int() const noexcept {
    return get_if<std::int64_t>();
  }

  /// \brief Returns the integer payload, or null when not an integer.
  [[nodiscard]] std::int64_t *as_int() noexcept {
    return get_if<std::int64_t>();
  }

  /// \brief Returns the float payload, or null when not a float (const).
  [[nodiscard]] const double *as_float() const noexcept {
    return get_if<double>();
  }

  /// \brief Returns the float payload, or null when not a float.
  [[nodiscard]] double *as_float() noexcept { return get_if<double>(); }

  /// \brief Returns the string payload, or null when not a string (const).
  [[nodiscard]] const std::string *as_string() const noexcept {
    return get_if<std::string>();
  }

  /// \brief Returns the string payload, or null when not a string.
  [[nodiscard]] std::string *as_string() noexcept {
    return get_if<std::string>();
  }

  /// \brief Returns the list payload, or null when not a list (const).
  [[nodiscard]] const value_list *as_list() const noexcept {
    return get_if<value_list>();
  }

  /// \brief Returns the list payload, or null when not a list.
  [[nodiscard]] value_list *as_list() noexcept { return get_if<value_list>(); }

  /// \brief Returns the table payload, or null when not a table (const).
  [[nodiscard]] const table *as_table() const noexcept {
    return get_if<table>();
  }

  /// \brief Returns the table payload, or null when not a table.
  [[nodiscard]] table *as_table() noexcept { return get_if<table>(); }

  /// \brief Returns the underlying variant (const).
  [[nodiscard]] const storage &data() const noexcept { return _data; }

  /// \brief Returns the underlying variant.
  [[nodiscard]] storage &data() noexcept { return _data; }

  /// \brief Deep equality of the payload (spans are ignored).
  friend bool operator==(const value &a, const value &b);

private:
  storage _data;
  source_span _span{};
};

/// \brief One named member of a `table`: key, value, and key location.
///
/// The parser records `key_span` for precise "duplicate key" diagnostics;
/// the writer uses it as a fallback error location for invalid keys.
struct entry {
  /// \brief Member name; must be a valid identifier to round-trip.
  std::string key;
  /// \brief Member value.
  value val;
  /// \brief Location of the key in source, or `no_span` when synthesized.
  source_span key_span{};
};

/// \brief Deep equality of values (spans are ignored).
[[nodiscard]] inline bool operator==(const value &a, const value &b) {
  return a._data == b._data;
}

/// \brief Equality of entries: same key and equal values (spans ignored).
[[nodiscard]] inline bool operator==(const entry &a, const entry &b) {
  return a.key == b.key && a.val == b.val;
}

/// \brief Equality of tables: same entries in the same order.
[[nodiscard]] inline bool operator==(const table &a, const table &b) {
  return a._entries == b._entries;
}

inline table::table() = default;
inline table::~table() = default;
inline table::table(const table &) = default;
inline table::table(table &&) noexcept = default;
inline table &table::operator=(const table &) = default;
inline table &table::operator=(table &&) noexcept = default;

/// \brief Returns the number of entries (inline).
inline std::size_t table::size() const noexcept { return _entries.size(); }
/// \brief Returns true when there are no entries (inline).
inline bool table::empty() const noexcept { return _entries.empty(); }

/// \brief Mutable begin iterator (inline, insertion order).
inline table::iterator table::begin() noexcept { return _entries.begin(); }
/// \brief Mutable end iterator (inline).
inline table::iterator table::end() noexcept { return _entries.end(); }

/// \brief Read-only begin iterator (inline, insertion order).
inline table::const_iterator table::begin() const noexcept {
  return _entries.begin();
}

/// \brief Read-only end iterator (inline).
inline table::const_iterator table::end() const noexcept {
  return _entries.end();
}

/// \brief Returns the printable name of a type (`"boolean"`, `"integer"`,
/// `"float"`, `"string"`, `"list"`, `"table"`).
///
/// Used in `type_mismatch` messages. Note the wire word for floating point
/// is `"float"` (backed by `double`).
[[nodiscard]] std::string_view type_name(value_type type) noexcept;

} // namespace orchard::dot
