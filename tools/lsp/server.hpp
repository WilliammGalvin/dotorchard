#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/base/source_file.hpp>

#include "json.hpp"

/// \file server.hpp
/// \brief LSP server: stdio framing, JSON-RPC dispatch, and per-document
/// analysis backed by `orchard::dot::load()`.
///
/// Framing follows the LSP `Content-Length` header protocol on both
/// directions. Each open document keeps its buffer text plus a persistent
/// `source_map` (which must outlive the diagnostics derived from it).
namespace orchard_lsp {

/// \brief State for one open document: the latest buffer text, its version,
/// and the source map backing the most recent analysis.
struct OpenDocument {
  /// \brief The document URI as sent by the client.
  std::string uri;
  /// \brief The latest full buffer text.
  std::string text;
  /// \brief The latest `textDocument/version`, when the client sent one.
  long long version = 0;
  /// \brief Whether `version` is meaningful.
  bool has_version = false;
  /// \brief Source map backing `last_diags`; replaced on every analysis.
  std::unique_ptr<orchard::dot::source_map> map =
      std::make_unique<orchard::dot::source_map>();
  /// \brief Diagnostics from the most recent analysis, kept alive with `map`.
  orchard::dot::diagnostics last_diags;
};

/// \brief The language server. All state lives here so `handle()` stays
/// testable without stdio.
class Server {
public:
  Server() = default;

  /// \brief Handles one raw message body.
  ///
  /// \param body The JSON message text (without framing headers).
  /// \returns The raw JSON bodies to send back, in order: at most one
  ///   response followed by any notifications (currently at most one
  ///   `publishDiagnostics`).
  [[nodiscard]] std::vector<std::string> handle(const std::string &body);

  /// \brief Runs the stdio framing loop until EOF or the `exit`
  /// notification. \returns The process exit code.
  int run();

  /// \brief Whether the `exit` notification was received.
  [[nodiscard]] bool exit_requested() const noexcept {
    return exit_requested_;
  }

private:
  [[nodiscard]] std::vector<std::string>
  on_request(const JsonValue &message, const JsonValue &id);
  [[nodiscard]] std::vector<std::string>
  on_notification(const JsonValue &message);
  /// \brief Revalidates `doc` and returns its diagnostics as a JSON array.
  [[nodiscard]] JsonValue analyze(OpenDocument &doc);
  /// \brief Builds a `textDocument/publishDiagnostics` notification body.
  [[nodiscard]] std::string publish(const OpenDocument &doc,
                                    const JsonValue &diags, bool with_version);

  std::unordered_map<std::string, OpenDocument> docs_;
  /// \brief Whether the client negotiated UTF-16 positions at `initialize`.
  ///
  /// Our spans are byte offsets, which are UTF-8 positions directly. When a
  /// client such as VS Code only accepts UTF-16, ranges are converted to
  /// UTF-16 code units when rendering diagnostics.
  bool use_utf16_ = false;
  bool shutdown_requested_ = false;
  bool exit_requested_ = false;
  int exit_code_ = 0;
};

} // namespace orchard_lsp
