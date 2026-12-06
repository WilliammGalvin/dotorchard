#include "server.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <orchard/dot.hpp>
#include <orchard/dot/version.hpp>

namespace orchard_lsp {

namespace {

namespace dot = orchard::dot;

constexpr std::string_view kServerName = "orchard-dot-lsp";
constexpr std::string_view kDiagnosticSource = "orchard-dot";

bool starts_with(std::string_view text, std::string_view prefix) {
  return text.size() >= prefix.size() &&
         text.substr(0, prefix.size()) == prefix;
}

int hex_value(char c) noexcept {
  if (c >= '0' && c <= '9')
    return c - '0';
  if (c >= 'a' && c <= 'f')
    return c - 'a' + 10;
  if (c >= 'A' && c <= 'F')
    return c - 'A' + 10;
  return -1;
}

/// \brief Percent-decodes a URI component (`%XX` → byte, `+` stays literal).
std::string percent_decode(std::string_view in) {
  std::string out;
  out.reserve(in.size());
  for (std::size_t i = 0; i < in.size();) {
    if (in[i] == '%' && in.size() - i >= 3) {
      const int hi = hex_value(in[i + 1]);
      const int lo = hex_value(in[i + 2]);
      if (hi >= 0 && lo >= 0) {
        const int byte = hi * 16 + lo;
        out.push_back(static_cast<char>(byte));
        i += 3;
        continue;
      }
    }
    out.push_back(in[i]);
    ++i;
  }
  return out;
}

/// \brief Maps a `file://` URI to a filesystem path.
///
/// Returns null for non-file schemes (`untitled:`, ...), which use string
/// validation semantics instead.
std::optional<std::string> file_uri_to_path(std::string_view uri) {
  if (!starts_with(uri, "file://"))
    return std::nullopt;

  std::string_view rest = uri.substr(7);
  if (starts_with(rest, "localhost/"))
    rest = rest.substr(9); // "localhost" is 9 chars; keeps the leading '/'.

  const std::size_t cut = rest.find_first_of("?#");
  if (cut != std::string_view::npos)
    rest = rest.substr(0, cut);

  return percent_decode(rest);
}

JsonValue make_response(const JsonValue &id, JsonValue result) {
  JsonValue message = JsonValue::object();
  message.set("jsonrpc", JsonValue::text("2.0"));
  message.set("id", id);
  message.set("result", std::move(result));
  return message;
}

JsonValue make_error(const JsonValue &id, long long code,
                     std::string_view text) {
  JsonValue error = JsonValue::object();
  error.set("code", JsonValue::integer(code));
  error.set("message", JsonValue::text(text));
  JsonValue message = JsonValue::object();
  message.set("jsonrpc", JsonValue::text("2.0"));
  message.set("id", id);
  message.set("error", std::move(error));
  return message;
}

// Counts UTF-16 code units in the first `byte_prefix` bytes of `line`
// (astral characters count two). Used when the client negotiated UTF-16;
// our spans are byte offsets, which are UTF-8 positions directly.
long long utf16_units(std::string_view line, std::size_t byte_prefix) {
  long long units = 0;
  const std::size_t n = std::min(byte_prefix, line.size());
  std::size_t i = 0;
  while (i < n) {
    const unsigned char c = static_cast<unsigned char>(line[i]);
    std::size_t width = 1;
    if ((c & 0x80) == 0) {
      width = 1;
    } else if ((c & 0xE0) == 0xC0) {
      width = 2;
    } else if ((c & 0xF0) == 0xE0) {
      width = 3;
    } else if ((c & 0xF8) == 0xF0) {
      width = 4;
    } else {
      width = 1; // stray continuation byte: count one, move on
    }
    if (i + width > n)
      break; // span cut inside a character: stop at the boundary
    units += (width == 4) ? 2 : 1;
    i += width;
  }
  return units;
}

JsonValue diagnostics_to_json(const dot::diagnostics &diags,
                               const dot::source_map &map, bool utf16) {
  JsonValue out = JsonValue::array();
  for (const auto &diag : diags) {
    long long start_line = 0;
    long long start_char = 0;
    long long end_line = 0;
    long long end_char = 0;
    if (diag.span.has_file() &&
        static_cast<std::size_t>(diag.span.file) < map.size()) {
      const dot::source_file &file = map.get(diag.span.file);
      const dot::line_col begin = file.locate(diag.span.begin);
      const dot::line_col end = file.locate(diag.span.end);
      // `locate()` is 1-based with byte columns; LSP ranges are 0-based.
      // UTF-8 positions are byte offsets directly; UTF-16 positions count
      // code units along the line text.
      start_line = static_cast<long long>(begin.line) - 1;
      end_line = static_cast<long long>(end.line) - 1;
      long long start_col = static_cast<long long>(begin.column) - 1;
      long long end_col = static_cast<long long>(end.column) - 1;
      if (start_col < 0)
        start_col = 0;
      if (end_col < 0)
        end_col = 0;
      if (utf16) {
        start_char = utf16_units(file.line_text(begin.line),
                                 static_cast<std::size_t>(start_col));
        end_char = utf16_units(file.line_text(end.line),
                               static_cast<std::size_t>(end_col));
      } else {
        start_char = start_col;
        end_char = end_col;
      }
      if (start_line < 0)
        start_line = 0;
      if (end_line < 0)
        end_line = 0;
    }

    long long severity = 1;
    if (diag.level == dot::severity::warning)
      severity = 2;
    else if (diag.level == dot::severity::note)
      severity = 3;

    JsonValue start = JsonValue::object();
    start.set("line", JsonValue::integer(start_line));
    start.set("character", JsonValue::integer(start_char));
    JsonValue end = JsonValue::object();
    end.set("line", JsonValue::integer(end_line));
    end.set("character", JsonValue::integer(end_char));
    JsonValue range = JsonValue::object();
    range.set("start", std::move(start));
    range.set("end", std::move(end));

    JsonValue item = JsonValue::object();
    item.set("range", std::move(range));
    item.set("severity", JsonValue::integer(severity));
    item.set("code", JsonValue::text(std::string(dot::code_name(diag.code))));
    item.set("source", JsonValue::text(kDiagnosticSource));
    item.set("message", JsonValue::text(diag.message));
    out.push(std::move(item));
  }
  return out;
}

bool read_line(std::string &line) {
  line.clear();
  int c = 0;
  bool any = false;
  while ((c = std::getchar()) != EOF) {
    any = true;
    if (c == '\n')
      break;
    line.push_back(static_cast<char>(c));
  }
  if (!any)
    return false;
  if (!line.empty() && line.back() == '\r')
    line.pop_back();
  return true;
}

bool read_message(std::string &body) {
  std::string line;
  std::size_t length = 0;
  bool have_length = false;
  bool saw_header = false;
  while (read_line(line)) {
    if (line.empty())
      break;
    saw_header = true;
    const std::size_t colon = line.find(':');
    if (colon == std::string::npos)
      continue;
    std::string name = line.substr(0, colon);
    for (char &c : name)
      c = static_cast<char>(
          std::tolower(static_cast<unsigned char>(c)));
    if (name != "content-length")
      continue;
    std::string_view value(line);
    value = value.substr(colon + 1);
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t'))
      value.remove_prefix(1);
    std::size_t parsed = 0;
    bool digits = false;
    for (const char c : value) {
      if (c < '0' || c > '9')
        break;
      digits = true;
      const auto digit = static_cast<std::size_t>(c - '0');
      if (parsed > (static_cast<std::size_t>(-1) - digit) / 10)
        return false; // overflow: cannot frame, drop the stream.
      parsed = parsed * 10 + digit;
    }
    if (!digits)
      return false;
    length = parsed;
    have_length = true;
  }

  if (!saw_header || !have_length)
    return false;

  body.resize(length);
  std::size_t got = 0;
  while (got < length) {
    const std::size_t n =
        std::fread(body.data() + got, 1, length - got, stdin);
    if (n == 0)
      return false; // EOF or read error mid-body.
    got += n;
  }
  return true;
}

void write_message(const std::string &body) {
  const std::string header =
      "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n";
  std::fwrite(header.data(), 1, header.size(), stdout);
  std::fwrite(body.data(), 1, body.size(), stdout);
  std::fflush(stdout);
}

} // namespace

JsonValue Server::analyze(OpenDocument &doc) {
  // Fresh map per analysis; it must outlive the diagnostics it backs, so it
  // lives on the document alongside a copy of those diagnostics.
  doc.map = std::make_unique<dot::source_map>();
  dot::source_map &map = *doc.map;

  dot::diagnostics diags;
  if (const auto path = file_uri_to_path(doc.uri)) {
    const dot::file_path fs_path(*path);
    bool same_as_disk = false;
    if (const auto disk = dot::read_text_file(fs_path))
      same_as_disk = (*disk == doc.text);

    if (same_as_disk) {
      // Buffer matches disk: full directive/sibling semantics from the file.
      if (auto loaded = dot::load(map, fs_path))
        diags = std::move(loaded->warnings);
      else
        diags = std::move(loaded.error());
    } else {
      // Unsaved buffer: string semantics under the file's display name.
      if (auto loaded = dot::load(map, *path, doc.text))
        diags = std::move(loaded->warnings);
      else
        diags = std::move(loaded.error());
    }
  } else {
    // Non-file scheme (`untitled:`, ...): string semantics; the resolver
    // path is empty so there is no sibling default.
    if (auto loaded = dot::load(map, doc.uri, doc.text))
      diags = std::move(loaded->warnings);
    else
      diags = std::move(loaded.error());
  }

  doc.last_diags = diags;
  return diagnostics_to_json(diags, map, use_utf16_);
}

std::string Server::publish(const OpenDocument &doc, const JsonValue &diags,
                            bool with_version) {
  JsonValue params = JsonValue::object();
  params.set("uri", JsonValue::text(doc.uri));
  if (with_version && doc.has_version)
    params.set("version", JsonValue::integer(doc.version));
  params.set("diagnostics", diags);
  JsonValue message = JsonValue::object();
  message.set("jsonrpc", JsonValue::text("2.0"));
  message.set("method", JsonValue::text("textDocument/publishDiagnostics"));
  message.set("params", std::move(params));
  return dump_json(message);
}

std::vector<std::string> Server::on_request(const JsonValue &message,
                                            const JsonValue &id) {
  const JsonValue *method_value = message.find("method");
  if (method_value == nullptr ||
      method_value->type() != JsonValue::Type::String)
    return {dump_json(make_error(id, -32600, "Invalid request"))};

  const std::string &method = method_value->as_string();
  if (method == "initialize") {
    // Negotiate the position encoding from the client's list. Our spans are
    // byte offsets (UTF-8 positions directly); if the client cannot do
    // UTF-8, convert to UTF-16 code units when rendering ranges.
    use_utf16_ = false;
    // `general` lives inside the client's `capabilities`
    // (`params.capabilities.general.positionEncodings`).
    if (const JsonValue *params = message.find("params");
        params != nullptr && params->type() == JsonValue::Type::Object) {
      if (const JsonValue *caps = params->find("capabilities");
          caps != nullptr && caps->type() == JsonValue::Type::Object) {
        if (const JsonValue *general = caps->find("general");
            general != nullptr &&
            general->type() == JsonValue::Type::Object) {
          if (const JsonValue *encodings = general->find("positionEncodings");
              encodings != nullptr &&
              encodings->type() == JsonValue::Type::Array) {
            bool has_utf8 = false;
            bool has_utf16 = false;
            for (const auto &encoding : encodings->items()) {
              if (encoding.type() != JsonValue::Type::String)
                continue;
              has_utf8 = has_utf8 || encoding.as_string() == "utf-8";
              has_utf16 = has_utf16 || encoding.as_string() == "utf-16";
            }
            use_utf16_ = !has_utf8 && has_utf16;
          }
        }
      }
    }
    JsonValue capabilities = JsonValue::object();
    capabilities.set("positionEncoding", JsonValue::text(use_utf16_ ? "utf-16" : "utf-8"));
    capabilities.set("textDocumentSync", JsonValue::integer(1));
    JsonValue server_info = JsonValue::object();
    server_info.set("name", JsonValue::text(kServerName));
    server_info.set("version",
                    JsonValue::text(std::string(dot::version_string)));
    JsonValue result = JsonValue::object();
    result.set("capabilities", std::move(capabilities));
    result.set("serverInfo", std::move(server_info));
    return {dump_json(make_response(id, std::move(result)))};
  }

  if (method == "shutdown") {
    shutdown_requested_ = true;
    JsonValue result = JsonValue::null();
    return {dump_json(make_response(id, std::move(result)))};
  }

  return {dump_json(make_error(
      id, -32601, "Method not found: " + method))};
}

std::vector<std::string> Server::on_notification(const JsonValue &message) {
  std::vector<std::string> out;
  const JsonValue *method_value = message.find("method");
  if (method_value == nullptr ||
      method_value->type() != JsonValue::Type::String)
    return out;

  const std::string &method = method_value->as_string();
  const JsonValue *params = message.find("params");

  if (method == "exit") {
    exit_requested_ = true;
    exit_code_ = 0;
    return out;
  }

  if (method == "initialized" || method == "$/cancelRequest" ||
      method == "$/setTrace" || starts_with(method, "workspace/") ||
      starts_with(method, "window/") || starts_with(method, "$/"))
    return out;

  const JsonValue *doc_params = nullptr;
  if (params != nullptr &&
      params->type() == JsonValue::Type::Object)
    doc_params = params->find("textDocument");

  if (method == "textDocument/didOpen") {
    if (doc_params == nullptr ||
        doc_params->type() != JsonValue::Type::Object)
      return out;
    const JsonValue *uri = doc_params->find("uri");
    const JsonValue *text = doc_params->find("text");
    if (uri == nullptr || uri->type() != JsonValue::Type::String ||
        text == nullptr || text->type() != JsonValue::Type::String)
      return out;

    OpenDocument doc;
    doc.uri = uri->as_string();
    doc.text = text->as_string();
    const JsonValue *version = doc_params->find("version");
    if (version != nullptr &&
        version->type() == JsonValue::Type::Number) {
      doc.version = version->as_int64(0);
      doc.has_version = true;
    }

    auto inserted = docs_.insert_or_assign(doc.uri, std::move(doc));
    OpenDocument &stored = inserted.first->second;
    JsonValue diags = analyze(stored);
    out.push_back(publish(stored, diags, true));
    return out;
  }

  if (method == "textDocument/didChange") {
    if (doc_params == nullptr ||
        doc_params->type() != JsonValue::Type::Object)
      return out;
    const JsonValue *uri = doc_params->find("uri");
    if (uri == nullptr || uri->type() != JsonValue::Type::String)
      return out;

    auto it = docs_.find(uri->as_string());
    if (it == docs_.end())
      return out;

    if (params != nullptr) {
      const JsonValue *changes = params->find("contentChanges");
      if (changes != nullptr &&
          changes->type() == JsonValue::Type::Array &&
          !changes->items().empty()) {
        // Full sync: the last change carries the whole buffer.
        const JsonValue *text = changes->items().back().find("text");
        if (text != nullptr && text->type() == JsonValue::Type::String)
          it->second.text = text->as_string();
      }
    }

    const JsonValue *version = doc_params->find("version");
    if (version != nullptr &&
        version->type() == JsonValue::Type::Number) {
      it->second.version = version->as_int64(it->second.version);
      it->second.has_version = true;
    }

    JsonValue diags = analyze(it->second);
    out.push_back(publish(it->second, diags, true));
    return out;
  }

  if (method == "textDocument/didClose") {
    if (doc_params == nullptr ||
        doc_params->type() != JsonValue::Type::Object)
      return out;
    const JsonValue *uri = doc_params->find("uri");
    if (uri == nullptr || uri->type() != JsonValue::Type::String)
      return out;

    auto it = docs_.find(uri->as_string());
    if (it == docs_.end())
      return out;

    out.push_back(publish(it->second, diagnostics_to_json({}, *it->second.map, use_utf16_),
                          false));
    docs_.erase(it);
    return out;
  }

  if (method == "textDocument/didSave") {
    if (doc_params == nullptr ||
        doc_params->type() != JsonValue::Type::Object)
      return out;
    const JsonValue *uri = doc_params->find("uri");
    if (uri == nullptr || uri->type() != JsonValue::Type::String)
      return out;

    auto it = docs_.find(uri->as_string());
    if (it == docs_.end())
      return out;

    // Some clients send the saved text; prefer it, then re-read the disk
    // inside analyze() so file-backed docs regain full semantics.
    if (params != nullptr) {
      const JsonValue *text = params->find("text");
      if (text != nullptr && text->type() == JsonValue::Type::String)
        it->second.text = text->as_string();
    }

    JsonValue diags = analyze(it->second);
    out.push_back(publish(it->second, diags, true));
    return out;
  }

  // Unknown notifications are ignored.
  return out;
}

std::vector<std::string> Server::handle(const std::string &body) {
  auto parsed = parse_json(body);
  if (!parsed) {
    std::fputs(("orchard-dot-lsp: " + parsed.error() + "\n").c_str(), stderr);
    return {dump_json(make_error(JsonValue::null(), -32700, "Parse error"))};
  }

  const JsonValue &message = *parsed;
  if (message.type() != JsonValue::Type::Object)
    return {dump_json(
        make_error(JsonValue::null(), -32600, "Invalid request"))};

  const JsonValue *id = message.find("id");
  const JsonValue *method = message.find("method");
  if (method == nullptr || method->type() != JsonValue::Type::String) {
    if (id != nullptr)
      return {dump_json(
          make_error(*id, -32600, "Invalid request"))};
    return {};
  }
  if (id != nullptr && id->type() != JsonValue::Type::String &&
      id->type() != JsonValue::Type::Number &&
      id->type() != JsonValue::Type::Null)
    return {dump_json(
        make_error(JsonValue::null(), -32600, "Invalid request"))};

  if (id == nullptr)
    return on_notification(message);
  return on_request(message, *id);
}

int Server::run() {
  std::string body;
  while (read_message(body)) {
    for (const auto &out : handle(body))
      write_message(out);
    if (exit_requested_)
      return exit_code_;
  }
  return exit_code_;
}

} // namespace orchard_lsp
