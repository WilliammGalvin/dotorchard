#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/// \file json.hpp
/// \brief Minimal JSON value, parser, and writer for LSP input/output.
///
/// Only what the language server needs: parsing client messages (objects,
/// arrays, strings with `\u` escapes, numbers, booleans, null) and
/// serializing responses/notifications with correct string escaping.
/// Numbers keep their raw literal text so request ids round-trip exactly.
namespace orchard_lsp {

class JsonValue {
public:
  /// \brief The JSON type of a value.
  enum class Type : std::uint8_t {
    Null,
    Bool,
    Number,
    String,
    Array,
    Object,
  };

  /// \brief Builds a null value.
  [[nodiscard]] static JsonValue null() { return JsonValue{}; }
  /// \brief Builds a boolean value.
  [[nodiscard]] static JsonValue boolean(bool value);
  /// \brief Builds an integer number value.
  [[nodiscard]] static JsonValue integer(long long value);
  /// \brief Builds a number value from an already-validated JSON literal.
  ///
  /// The literal is kept verbatim so values round-trip byte-for-byte.
  [[nodiscard]] static JsonValue raw_number(std::string_view raw);
  /// \brief Builds a string value.
  [[nodiscard]] static JsonValue text(std::string_view value);
  /// \brief Builds an empty array value.
  [[nodiscard]] static JsonValue array();
  /// \brief Builds an empty object value.
  [[nodiscard]] static JsonValue object();

  /// \brief Returns the type of this value.
  [[nodiscard]] Type type() const noexcept { return type_; }
  /// \brief Returns the boolean payload (only valid for `Bool`).
  [[nodiscard]] bool boolean() const noexcept { return boolean_; }
  /// \brief Returns the raw number literal (only valid for `Number`).
  [[nodiscard]] const std::string &raw_number() const noexcept {
    return string_;
  }
  /// \brief Returns the string payload (only valid for `String`).
  [[nodiscard]] const std::string &as_string() const noexcept {
    return string_;
  }
  /// \brief Returns the array elements (only valid for `Array`).
  [[nodiscard]] const std::vector<JsonValue> &items() const noexcept {
    return items_;
  }
  /// \brief Returns the object members in insertion order (only valid for
  /// `Object`).
  [[nodiscard]] const std::vector<std::pair<std::string, JsonValue>> &
  fields() const noexcept {
    return fields_;
  }

  /// \brief Interprets a number value as an integer, truncating fractions.
  ///
  /// \param fallback Returned when this value is not a number or has no
  ///   leading digits.
  [[nodiscard]] long long as_int64(long long fallback) const noexcept;

  /// \brief Looks up an object member by key.
  ///
  /// \returns The member value, or null when this value is not an object or
  ///   has no such key.
  [[nodiscard]] const JsonValue *find(std::string_view key) const noexcept;

  /// \brief Appends an element (only valid for `Array`).
  void push(JsonValue value);
  /// \brief Inserts or replaces an object member (only valid for `Object`).
  void set(std::string key, JsonValue value);

private:
  Type type_ = Type::Null;
  bool boolean_ = false;
  // String payload for `String`, raw literal for `Number`.
  std::string string_;
  std::vector<JsonValue> items_;
  std::vector<std::pair<std::string, JsonValue>> fields_;
};

/// \brief Parses one complete JSON document.
///
/// \param text The document text.
/// \returns The parsed value, or an error message on failure.
[[nodiscard]] std::expected<JsonValue, std::string>
parse_json(const std::string &text);

/// \brief Serializes a value to its compact JSON form.
[[nodiscard]] std::string dump_json(const JsonValue &value);

} // namespace orchard_lsp
