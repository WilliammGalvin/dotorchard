#pragma once

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <iterator>
#include <orchard/dot/model/value.hpp>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/// \file contents.hpp
/// \brief Sorted-key view over a document root: `contents`.
///
/// `contents` owns a document `value` (usually a `table`) plus a sorted
/// index of positions into that table, so top-level fields can be read in
/// byte order by key regardless of the table's insertion order. A
/// non-table root behaves as empty for every read. Mutation goes through
/// `set()` / `erase()`, which rebuild the index to preserve sort order.
///
/// Only positions into the root are stored, never pointers, so copies and
/// moves stay safe. `root()` (and the implicit conversion to
/// `const value &`) keep `write(doc)` / `from_value<T>(doc)` working.
namespace orchard::dot {

/// \brief Owned document value with sorted-key access to top-level fields.
///
/// Keyed access is order-independent; positional access and iteration
/// visit entries in byte order by key. Renaming a key through a mutable
/// entry reference breaks the sort order until the next `set()` /
/// `erase()` rebuilds the index.
class contents {
public:
  /// \brief Forward iterator over entries in sorted-key order (read-only).
  ///
  /// Dereferencing resolves the current position against the live table,
  /// so iteration always reflects the root as it stands at dereference
  /// time.
  class const_iterator {
  public:
    /// \brief Iterator category (forward).
    using iterator_category = std::forward_iterator_tag;
    /// \brief Iterated type.
    using value_type = entry;
    /// \brief Pointer difference type.
    using difference_type = std::ptrdiff_t;
    /// \brief Pointer to the iterated entry.
    using pointer = const entry *;
    /// \brief Reference to the iterated entry.
    using reference = const entry &;

    /// \brief Creates a singular iterator (only assignment/comparison valid).
    const_iterator() noexcept : _owner(nullptr), _pos(0) {}

    /// \brief Returns the current entry in sorted order.
    [[nodiscard]] reference operator*() const { return (*_owner)[_pos]; }
    /// \brief Returns the current entry in sorted order.
    [[nodiscard]] pointer operator->() const { return &(*_owner)[_pos]; }

    /// \brief Advances to the next entry in sorted order.
    const_iterator &operator++() noexcept {
      ++_pos;
      return *this;
    }
    /// \brief Advances and returns the previous position.
    const_iterator operator++(int) noexcept {
      const_iterator copy(*this);
      ++_pos;
      return copy;
    }

    /// \brief Equality: same owner and position.
    friend bool operator==(const const_iterator &a,
                           const const_iterator &b) noexcept {
      return a._owner == b._owner && a._pos == b._pos;
    }
    /// \brief Inequality: same owner and position.
    friend bool operator!=(const const_iterator &a,
                           const const_iterator &b) noexcept {
      return !(a == b);
    }

  private:
    const contents *_owner;
    std::size_t _pos;

    const_iterator(const contents *owner, std::size_t pos) noexcept
        : _owner(owner), _pos(pos) {}

    friend class contents;
  };

  /// \brief Forward iterator over entries in sorted-key order (mutable).
  ///
  /// Same as `const_iterator`, but the entries may be modified through the
  /// returned references.
  class iterator {
  public:
    /// \brief Iterator category (forward).
    using iterator_category = std::forward_iterator_tag;
    /// \brief Iterated type.
    using value_type = entry;
    /// \brief Pointer difference type.
    using difference_type = std::ptrdiff_t;
    /// \brief Pointer to the iterated entry.
    using pointer = entry *;
    /// \brief Reference to the iterated entry.
    using reference = entry &;

    /// \brief Creates a singular iterator (only assignment/comparison valid).
    iterator() noexcept : _owner(nullptr), _pos(0) {}

    /// \brief Returns the current entry in sorted order.
    [[nodiscard]] reference operator*() const { return (*_owner)[_pos]; }
    /// \brief Returns the current entry in sorted order.
    [[nodiscard]] pointer operator->() const { return &(*_owner)[_pos]; }

    /// \brief Advances to the next entry in sorted order.
    iterator &operator++() noexcept {
      ++_pos;
      return *this;
    }
    /// \brief Advances and returns the previous position.
    iterator operator++(int) noexcept {
      iterator copy(*this);
      ++_pos;
      return copy;
    }

    /// \brief Equality: same owner and position.
    friend bool operator==(const iterator &a, const iterator &b) noexcept {
      return a._owner == b._owner && a._pos == b._pos;
    }
    /// \brief Inequality: same owner and position.
    friend bool operator!=(const iterator &a, const iterator &b) noexcept {
      return !(a == b);
    }

  private:
    contents *_owner;
    std::size_t _pos;

    iterator(contents *owner, std::size_t pos) noexcept
        : _owner(owner), _pos(pos) {}

    friend class contents;
  };

  /// \brief Creates empty contents (an empty table root).
  contents() = default;

  /// \brief Takes ownership of `root` and builds the sorted index.
  explicit contents(value root) : _root(std::move(root)) { rebuild(); }

  /// \brief Returns the value stored under `key`, or null when absent.
  ///
  /// Returns null when the root is not a table.
  [[nodiscard]] const value *get(std::string_view key) const noexcept {
    assert(index_sorted());
    const auto *tbl = _root.as_table();
    if (tbl == nullptr)
      return nullptr;
    return tbl->get(key);
  }

  /// \brief Returns the value stored under `key`, or null when absent.
  ///
  /// Returns null when the root is not a table.
  [[nodiscard]] value *get(std::string_view key) noexcept {
    assert(index_sorted());
    auto *tbl = _root.as_table();
    if (tbl == nullptr)
      return nullptr;
    return tbl->get(key);
  }

  /// \brief Returns true when `key` is present in the table.
  ///
  /// A non-table root contains nothing.
  [[nodiscard]] bool contains(std::string_view key) const noexcept {
    return get(key) != nullptr;
  }

  /// \brief Returns the number of top-level fields (0 for non-tables).
  [[nodiscard]] std::size_t size() const noexcept { return _order.size(); }

  /// \brief Returns true when there are no top-level fields.
  [[nodiscard]] bool empty() const noexcept { return _order.empty(); }

  /// \brief Returns the i-th entry in sorted-key order (byte order by key).
  ///
  /// The index must be less than `size()`.
  [[nodiscard]] const entry &operator[](std::size_t i) const {
    assert(index_sorted());
    assert(i < size());
    const auto *tbl = _root.as_table();
    assert(tbl != nullptr);
    const std::size_t idx = _order[i];
    assert(idx < tbl->size());
    return *(tbl->begin() +
             static_cast<table::container::difference_type>(idx));
  }

  /// \brief Returns the i-th entry in sorted-key order (mutable).
  ///
  /// The index must be less than `size()`. Renaming the returned entry's
  /// key breaks the sort order; `set()` / `erase()` rebuild it.
  [[nodiscard]] entry &operator[](std::size_t i) {
    assert(index_sorted());
    assert(i < size());
    auto *tbl = _root.as_table();
    assert(tbl != nullptr);
    const std::size_t idx = _order[i];
    assert(idx < tbl->size());
    return *(tbl->begin() +
             static_cast<table::container::difference_type>(idx));
  }

  /// \brief Read-only begin iterator (sorted-key order).
  [[nodiscard]] const_iterator begin() const noexcept {
    assert(index_sorted());
    return const_iterator(this, 0);
  }
  /// \brief Read-only end iterator.
  [[nodiscard]] const_iterator end() const noexcept {
    return const_iterator(this, size());
  }
  /// \brief Mutable begin iterator (sorted-key order).
  [[nodiscard]] iterator begin() noexcept {
    assert(index_sorted());
    return iterator(this, 0);
  }
  /// \brief Mutable end iterator.
  [[nodiscard]] iterator end() noexcept { return iterator(this, size()); }

  /// \brief Inserts or overwrites `key`, preserving sort order.
  ///
  /// A non-table root is reset to an empty table first.
  void set(std::string key, value v) {
    auto *tbl = _root.as_table();
    if (tbl == nullptr) {
      _root = value{table{}};
      tbl = _root.as_table();
      assert(tbl != nullptr);
    }
    tbl->set(std::move(key), std::move(v));
    rebuild();
  }

  /// \brief Removes `key` from the table.
  ///
  /// \returns True when an entry was removed; false when `key` was absent
  ///   or the root is not a table.
  bool erase(std::string_view key) {
    auto *tbl = _root.as_table();
    if (tbl == nullptr)
      return false;
    const bool removed = tbl->erase(key);
    if (removed)
      rebuild();
    return removed;
  }

  /// \brief Returns the owned document root (mutable).
  [[nodiscard]] value &root() noexcept { return _root; }

  /// \brief Returns the owned document root.
  [[nodiscard]] const value &root() const noexcept { return _root; }

  /// \brief Implicit read access to the owned root.
  ///
  /// Keeps `write(doc)` and `from_value<T>(doc)` working on `contents`.
  // NOLINTNEXTLINE(google-explicit-constructor)
  operator const value &() const noexcept { return _root; }

private:
  value _root;
  std::vector<std::size_t> _order; // sorted positions into the table

  /// \brief Debug-only check that the index matches the root's key order.
  ///
  /// Renaming a key through a mutable entry reference breaks this until
  /// the next `set()` / `erase()`; debug builds catch the misuse at the
  /// next read instead of silently returning misordered entries.
  [[nodiscard]] bool index_sorted() const noexcept {
    const auto *tbl = _root.as_table();
    if (tbl == nullptr)
      return _order.empty();
    if (_order.size() != tbl->size())
      return false;
    for (std::size_t i = 1; i < _order.size(); ++i) {
      const auto prev = static_cast<table::container::difference_type>(
          _order[i - 1]);
      const auto curr =
          static_cast<table::container::difference_type>(_order[i]);
      if (!((tbl->begin() + prev)->key < (tbl->begin() + curr)->key))
        return false;
    }
    return true;
  }

  void rebuild() {
    _order.clear();
    const auto *tbl = _root.as_table();
    if (tbl == nullptr)
      return;
    const std::size_t n = tbl->size();
    _order.reserve(n);
    for (std::size_t i = 0; i < n; ++i)
      _order.push_back(i);
    std::sort(_order.begin(), _order.end(),
              [tbl](std::size_t a, std::size_t b) {
                const auto left =
                    static_cast<table::container::difference_type>(a);
                const auto right =
                    static_cast<table::container::difference_type>(b);
                return (tbl->begin() + left)->key <
                       (tbl->begin() + right)->key;
              });
  }
};

} // namespace orchard::dot
