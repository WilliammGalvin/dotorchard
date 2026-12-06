#include "json.hpp"

#include <cstdlib>
#include <string>

namespace orchard_lsp {

JsonValue JsonValue::boolean(bool value) {
  JsonValue out;
  out.type_ = Type::Bool;
  out.boolean_ = value;
  return out;
}

JsonValue JsonValue::integer(long long value) {
  JsonValue out;
  out.type_ = Type::Number;
  out.string_ = std::to_string(value);
  return out;
}

JsonValue JsonValue::raw_number(std::string_view raw) {
  JsonValue out;
  out.type_ = Type::Number;
  out.string_ = std::string(raw);
  return out;
}

JsonValue JsonValue::text(std::string_view value) {
  JsonValue out;
  out.type_ = Type::String;
  out.string_ = std::string(value);
  return out;
}

JsonValue JsonValue::array() {
  JsonValue out;
  out.type_ = Type::Array;
  return out;
}

JsonValue JsonValue::object() {
  JsonValue out;
  out.type_ = Type::Object;
  return out;
}

long long JsonValue::as_int64(long long fallback) const noexcept {
  if (type_ != Type::Number || string_.empty())
    return fallback;

  const char *begin = string_.c_str();
  char *end = nullptr;
  const long long value = std::strtoll(begin, &end, 10);
  if (end == begin)
    return fallback;

  return value;
}

const JsonValue *JsonValue::find(std::string_view key) const noexcept {
  if (type_ != Type::Object)
    return nullptr;

  for (const auto &[name, value] : fields_) {
    if (name == key)
      return &value;
  }

  return nullptr;
}

void JsonValue::push(JsonValue value) { items_.push_back(std::move(value)); }

void JsonValue::set(std::string key, JsonValue value) {
  for (auto &[name, slot] : fields_) {
    if (name == key) {
      slot = std::move(value);
      return;
    }
  }

  fields_.emplace_back(std::move(key), std::move(value));
}

namespace {

int hex_value(char c) noexcept {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  return -1;
}

void append_utf8(std::string &out, std::uint32_t code) {
  if (code < 0x80) {
    out.push_back(static_cast<char>(code));
    return;
  }

  if (code < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (code >> 6)));
    out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    return;
  }

  if (code < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (code >> 12)));
    out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
    return;
  }

  out.push_back(static_cast<char>(0xF0 | (code >> 18)));
  out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
  out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
  out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
}

// Parses one `\uXXXX` escape; `cursor` points past the `u`. On success the
// code point is stored in `code`, `cursor` advances past the four digits,
// and true is returned.
bool parse_hex4(const char *&cursor, const char *end, std::uint32_t &code) {
  if (static_cast<std::size_t>(end - cursor) < 4)
    return false;

  std::uint32_t value = 0;
  for (int i = 0; i < 4; ++i) {
    const int digit = hex_value(cursor[i]);
    if (digit < 0)
      return false;
    value = value * 16 + static_cast<std::uint32_t>(digit);
  }

  cursor += 4;
  code = value;
  return true;
}

constexpr int kMaxDepth = 128;

class Parser {
public:
  explicit Parser(const std::string &text)
      : begin_(text.data()), cursor_(text.data()),
        end_(text.data() + text.size()) {}

  std::expected<JsonValue, std::string> run() {
    skip_ws();
    auto value = parse_value(0);
    if (!value)
      return value;
    skip_ws();
    if (cursor_ != end_)
      return std::unexpected(error("unexpected trailing characters"));

    return value;
  }

private:
  [[nodiscard]] std::string error(std::string_view what) const {
    const std::size_t offset =
        static_cast<std::size_t>(cursor_ > begin_ ? cursor_ - begin_ : 0);
    return "invalid JSON at offset " + std::to_string(offset) + ": " +
           std::string(what);
  }

  void skip_ws() {
    while (cursor_ != end_) {
      switch (*cursor_) {
      case ' ':
      case '\t':
      case '\n':
      case '\r':
        ++cursor_;
        continue;
      default:
        return;
      }
    }
  }

  std::expected<JsonValue, std::string> fail(std::string_view what) {
    return std::unexpected(error(what));
  }

  std::expected<JsonValue, std::string> parse_literal(std::string_view word,
                                                      JsonValue value) {
    const std::size_t left = static_cast<std::size_t>(end_ - cursor_);
    if (left < word.size() || std::string_view(cursor_, word.size()) != word)
      return fail("unexpected literal");

    cursor_ += word.size();
    return value;
  }

  std::expected<JsonValue, std::string> parse_value(int depth) {
    if (depth > kMaxDepth)
      return fail("nesting too deep");
    if (cursor_ == end_)
      return fail("unexpected end of input");

    switch (*cursor_) {
    case 'n':
      return parse_literal("null", JsonValue::null());
    case 't':
      return parse_literal("true", JsonValue::boolean(true));
    case 'f':
      return parse_literal("false", JsonValue::boolean(false));
    case '"':
      return parse_string();
    case '[':
      return parse_array(depth);
    case '{':
      return parse_object(depth);
    default:
      break;
    }

    if (*cursor_ == '-' || (*cursor_ >= '0' && *cursor_ <= '9'))
      return parse_number();

    return fail("unexpected character");
  }

  std::expected<JsonValue, std::string> parse_number() {
    const char *start = cursor_;
    if (*cursor_ == '-')
      ++cursor_;

    if (cursor_ == end_)
      return fail("malformed number");

    if (*cursor_ == '0') {
      ++cursor_;
    } else if (*cursor_ >= '1' && *cursor_ <= '9') {
      while (cursor_ != end_ && *cursor_ >= '0' && *cursor_ <= '9')
        ++cursor_;
    } else {
      return fail("malformed number");
    }

    if (cursor_ != end_ && *cursor_ == '.') {
      ++cursor_;
      const char *frac = cursor_;
      while (cursor_ != end_ && *cursor_ >= '0' && *cursor_ <= '9')
        ++cursor_;
      if (cursor_ == frac)
        return fail("malformed number");
    }

    if (cursor_ != end_ && (*cursor_ == 'e' || *cursor_ == 'E')) {
      ++cursor_;
      if (cursor_ != end_ && (*cursor_ == '+' || *cursor_ == '-'))
        ++cursor_;
      const char *exp = cursor_;
      while (cursor_ != end_ && *cursor_ >= '0' && *cursor_ <= '9')
        ++cursor_;
      if (cursor_ == exp)
        return fail("malformed number");
    }

    return JsonValue::raw_number(std::string_view(start, cursor_));
  }

  std::expected<JsonValue, std::string> parse_string_body(std::string &out) {
    // `cursor_` points at the opening quote.
    ++cursor_;
    while (cursor_ != end_) {
      const char c = *cursor_;
      if (c == '"') {
        ++cursor_;
        return JsonValue::text(out);
      }

      if (c != '\\') {
        if (static_cast<unsigned char>(c) < 0x20)
          return fail("unescaped control character in string");
        out.push_back(c);
        ++cursor_;
        continue;
      }

      ++cursor_;
      if (cursor_ == end_)
        return fail("unterminated escape");

      switch (*cursor_) {
      case '"':
        out.push_back('"');
        ++cursor_;
        break;
      case '\\':
        out.push_back('\\');
        ++cursor_;
        break;
      case '/':
        out.push_back('/');
        ++cursor_;
        break;
      case 'b':
        out.push_back('\b');
        ++cursor_;
        break;
      case 'f':
        out.push_back('\f');
        ++cursor_;
        break;
      case 'n':
        out.push_back('\n');
        ++cursor_;
        break;
      case 'r':
        out.push_back('\r');
        ++cursor_;
        break;
      case 't':
        out.push_back('\t');
        ++cursor_;
        break;
      case 'u': {
        ++cursor_;
        std::uint32_t code = 0;
        if (!parse_hex4(cursor_, end_, code))
          return fail("malformed unicode escape");

        if (code >= 0xD800 && code <= 0xDBFF) {
          // High surrogate: require a paired low surrogate.
          if (static_cast<std::size_t>(end_ - cursor_) < 6 ||
              cursor_[0] != '\\' || cursor_[1] != 'u')
            return fail("unpaired surrogate escape");

          cursor_ += 2;
          std::uint32_t low = 0;
          if (!parse_hex4(cursor_, end_, low) || low < 0xDC00 ||
              low > 0xDFFF)
            return fail("unpaired surrogate escape");

          code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
        } else if (code >= 0xDC00 && code <= 0xDFFF) {
          return fail("unpaired surrogate escape");
        }

        append_utf8(out, code);
        break;
      }
      default:
        return fail("unknown escape");
      }
    }

    return fail("unterminated string");
  }

  std::expected<JsonValue, std::string> parse_string() {
    std::string out;
    return parse_string_body(out);
  }

  std::expected<JsonValue, std::string> parse_array(int depth) {
    ++cursor_; // consume '['
    JsonValue out = JsonValue::array();
    skip_ws();
    if (cursor_ != end_ && *cursor_ == ']') {
      ++cursor_;
      return out;
    }

    while (true) {
      skip_ws();
      auto item = parse_value(depth + 1);
      if (!item)
        return item;
      out.push(std::move(*item));
      skip_ws();
      if (cursor_ == end_)
        return fail("unterminated array");
      if (*cursor_ == ',') {
        ++cursor_;
        continue;
      }
      if (*cursor_ == ']') {
        ++cursor_;
        return out;
      }
      return fail("expected ',' or ']' in array");
    }
  }

  std::expected<JsonValue, std::string> parse_object(int depth) {
    ++cursor_; // consume '{'
    JsonValue out = JsonValue::object();
    skip_ws();
    if (cursor_ != end_ && *cursor_ == '}') {
      ++cursor_;
      return out;
    }

    while (true) {
      skip_ws();
      if (cursor_ == end_ || *cursor_ != '"')
        return fail("expected string key in object");

      std::string key;
      auto key_value = parse_string_body(key);
      if (!key_value)
        return std::unexpected(std::move(key_value.error()));

      skip_ws();
      if (cursor_ == end_ || *cursor_ != ':')
        return fail("expected ':' in object");
      ++cursor_;
      skip_ws();

      auto value = parse_value(depth + 1);
      if (!value)
        return value;
      out.set(std::move(key), std::move(*value));

      skip_ws();
      if (cursor_ == end_)
        return fail("unterminated object");
      if (*cursor_ == ',') {
        ++cursor_;
        continue;
      }
      if (*cursor_ == '}') {
        ++cursor_;
        return out;
      }
      return fail("expected ',' or '}' in object");
    }
  }

  const char *begin_;
  const char *cursor_;
  const char *end_;
};

void escape_into(std::string &out, std::string_view text) {
  constexpr char kHex[] = "0123456789abcdef";
  for (const char c : text) {
    const auto u = static_cast<unsigned char>(c);
    switch (u) {
    case '"':
      out += "\\\"";
      break;
    case '\\':
      out += "\\\\";
      break;
    case '\b':
      out += "\\b";
      break;
    case '\f':
      out += "\\f";
      break;
    case '\n':
      out += "\\n";
      break;
    case '\r':
      out += "\\r";
      break;
    case '\t':
      out += "\\t";
      break;
    default:
      if (u < 0x20) {
        out += "\\u00";
        out.push_back(kHex[(u >> 4) & 0x0F]);
        out.push_back(kHex[u & 0x0F]);
      } else {
        out.push_back(c);
      }
      break;
    }
  }
}

void append_json(std::string &out, const JsonValue &value) {
  switch (value.type()) {
  case JsonValue::Type::Null:
    out += "null";
    break;
  case JsonValue::Type::Bool:
    out += value.boolean() ? "true" : "false";
    break;
  case JsonValue::Type::Number:
    out += value.raw_number().empty() ? "0" : value.raw_number();
    break;
  case JsonValue::Type::String:
    out.push_back('"');
    escape_into(out, value.as_string());
    out.push_back('"');
    break;
  case JsonValue::Type::Array: {
    out.push_back('[');
    bool first = true;
    for (const auto &item : value.items()) {
      if (!first)
        out.push_back(',');
      first = false;
      append_json(out, item);
    }
    out.push_back(']');
    break;
  }
  case JsonValue::Type::Object: {
    out.push_back('{');
    bool first = true;
    for (const auto &[key, member] : value.fields()) {
      if (!first)
        out.push_back(',');
      first = false;
      out.push_back('"');
      escape_into(out, key);
      out.push_back('"');
      out.push_back(':');
      append_json(out, member);
    }
    out.push_back('}');
    break;
  }
  }
}

} // namespace

std::expected<JsonValue, std::string> parse_json(const std::string &text) {
  Parser parser(text);
  return parser.run();
}

std::string dump_json(const JsonValue &value) {
  std::string out;
  append_json(out, value);
  return out;
}

} // namespace orchard_lsp
