#pragma once

#include <expected>
#include <functional>
#include <optional>
#include <orchard/dot/base/diagnostic.hpp>
#include <orchard/dot/base/file_io.hpp>
#include <orchard/dot/base/source_file.hpp>
#include <orchard/dot/model/contents.hpp>
#include <orchard/dot/model/convert.hpp>
#include <orchard/dot/model/value.hpp>
#include <orchard/dot/schema/schema.hpp>
#include <orchard/dot/schema/validator.hpp>
#include <orchard/dot/syntax/directive.hpp>
#include <string>
#include <string_view>
#include <utility>

/// \file pipeline.hpp
/// \brief Verified loading: directive → schema → checked `value` / model.
///
/// This is the only document pipeline. The schema is always resolved from
/// the document itself: the top-of-file directive (`@schema`, `@no-schema`,
/// `@contained`, or a host-defined `@tag`) or, when absent, the sibling
/// `<stem>.schema.orchard` convention. Custom tags are deferred to a
/// `custom_directive_resolver`; without one the load fails closed with
/// `unresolved_directive`. Documents are never silently left unvalidated —
/// resolution failure is a `missing_schema` error.
///
/// Every step stores its sources in `map` (which must outlive the result)
/// and failures aggregate into a `diagnostics` vector for `render_all()`.
namespace orchard::dot {

// The `loaded_document::contents` member intentionally shares its name with
// its type (so call sites read `doc->contents`); silence that warning for
// the declaration only. GCC names it -Wchanges-meaning and promotes it to
// an error under this project's flags; other compilers are unaffected.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wchanges-meaning"
#endif

/// \brief A successfully loaded document plus non-fatal warnings.
///
/// `contents` is the verified document (with defaults applied), or the
/// parsed value as-is for `@no-schema`. Read top-level fields in
/// sorted-key order through `contents` (`get()` / `operator[]` /
/// iteration); the raw root stays available as `contents.root()` for
/// `write()` / `from_value<T>()` (which also accept `contents` directly
/// via its implicit conversion). `warnings` holds `severity::warning`
/// diagnostics (e.g. `redundant_directive`); it is empty when clean and
/// never contains errors — errors fail the load instead (see
/// `has_errors()`).
struct loaded_document {
  /// \brief The verified (or explicitly unvalidated) document contents.
  ///
  /// Sorted-key access over the document root; a non-table root behaves
  /// as empty for every read.
  contents contents;
  /// \brief Non-fatal warnings; empty when clean.
  diagnostics warnings;
  /// \brief The directive the document carried (`none` when absent).
  ///
  /// Kept so hosts can re-emit it (see `write_document()`); it never
  /// affects validation, which already ran.
  schema_directive directive;
};

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif

/// \brief A successfully loaded model plus non-fatal warnings.
///
/// See `loaded_document`; `model` is the converted `T` and `warnings` the
/// same warnings `load()` would have reported. `directive` is the
/// document's directive (`none` when absent), kept for re-emitting.
template <class T> struct loaded_model {
  /// \brief The converted model.
  T model;
  /// \brief Non-fatal warnings; empty when clean.
  diagnostics warnings;
  /// \brief The directive the document carried (`none` when absent).
  schema_directive directive;
};

/// \brief Resolves a host-defined directive tag to a schema.
///
/// The library does not assign meaning to custom tags such as `@cherry`;
/// it only parses them. When `load()` meets one, it calls this resolver
/// with the tag (without the leading `@`) and the document path (empty
/// for string loads). Returning a schema links the document to it;
/// returning `std::nullopt` fails the load with `unresolved_directive`.
/// Returning an error propagates the host's own diagnostics instead of
/// the generic `unresolved_directive`, so prefer errors with a message
/// when the host knows why the tag was declined.
///
/// The resolver is called during the load and may capture host state.
using custom_directive_resolver = std::function<
    std::expected<std::optional<schema>, diagnostics>(std::string_view tag,
                                                      const file_path &document)>;

/// \brief Loads a document, resolving its schema from its directive/sibling.
///
/// Resolution order:
/// - `@schema "path"`: loads that schema, resolved relative to the
///   document file's directory; when it names the sibling schema the
///   loader would find without a directive, the load succeeds with a
///   `redundant_directive` warning;
/// - `@no-schema`: no validation; the parsed value is returned as-is;
/// - `@contained`: the schema is embedded in a top-level `schema { ... }`
///   table (declaration syntax), stripped before validation;
/// - `@tag` (host-defined): passed to the `custom_directive_resolver`
///   overload; without a resolver the load fails with
///   `unresolved_directive`. A resolver may also return its own
///   diagnostics to explain why a tag was declined.
/// - no directive: the sibling `<stem>.schema.orchard` next to the document
///   when one exists, otherwise a `missing_schema` diagnostic (fail-closed).
///
/// Defaults are applied and the document validated whenever a schema is
/// resolved.
///
/// \param map Source map both files are stored in (must outlive the result).
/// \param document `.orchard` document to load.
/// \returns The verified (or explicitly unvalidated) document plus warnings,
///   or all errors.
[[nodiscard]] std::expected<loaded_document, diagnostics> load(source_map &map,
                                                    const file_path &document);

/// \brief Loads a document, deferring custom directive tags to `resolve_custom`.
///
/// Behaves like the two-argument `load()` for primitive directives, and
/// calls `resolve_custom(tag, document)` for a custom directive such as
/// `@cherry`. A `nullopt` result fails with `unresolved_directive`; a
/// host error result propagates the host's diagnostics instead.
///
/// \param map Source map both files are stored in (must outlive the result).
/// \param document `.orchard` document to load.
/// \param resolve_custom Host callback that maps a tag to a schema.
/// \returns The verified document plus warnings, or all errors.
[[nodiscard]] std::expected<loaded_document, diagnostics>
load(source_map &map, const file_path &document,
     const custom_directive_resolver &resolve_custom);

/// \brief String overload of `load()` for in-memory documents.
///
/// `@schema` paths resolve against the current working directory and the
/// sibling default is unavailable, so a document without a directive fails
/// with `missing_schema`. Custom tags fail with `unresolved_directive`
/// unless the resolver overload is used.
///
/// \param map Source map the text is stored in (must outlive the result).
/// \param name Display name recorded for diagnostics.
/// \param text Document text, including any directive line.
/// \returns The verified (or explicitly unvalidated) document plus warnings,
///   or all errors.
[[nodiscard]] std::expected<loaded_document, diagnostics> load(source_map &map,
                                                     std::string name,
                                                     std::string text);

/// \brief String overload that defers custom tags to `resolve_custom`.
///
/// The resolver receives an empty document path because string loads have
/// no filesystem location.
///
/// \param map Source map the text is stored in (must outlive the result).
/// \param name Display name recorded for diagnostics.
/// \param text Document text, including any directive line.
/// \param resolve_custom Host callback that maps a tag to a schema.
/// \returns The verified document plus warnings, or all errors.
[[nodiscard]] std::expected<loaded_document, diagnostics>
load(source_map &map, std::string name, std::string text,
     const custom_directive_resolver &resolve_custom);

/// \brief Verifies and converts to `T` in one step.
///
/// Equivalent to `load()` followed by `from_value<T>()`, with the single
/// conversion error appended as a one-element vector. Use
/// `load_model_all<T>()` to aggregate conversion errors instead.
///
/// \tparam T Destination type (needs a `from_value` overload).
/// \param map Source map both files are stored in.
/// \param document `.orchard` document to load.
/// \returns The converted model plus warnings, or all
///   load/validation/conversion errors.
template <class T>
[[nodiscard]] std::expected<loaded_model<T>, diagnostics>
load_model(source_map &map, const file_path &document) {
  auto doc = load(map, document);
  if (!doc)
    return std::unexpected(std::move(doc.error()));

  auto model = from_value<T>(doc->contents);
  if (!model)
    return std::unexpected(diagnostics{std::move(model.error())});

  return loaded_model<T>{
      std::move(*model), std::move(doc->warnings), std::move(doc->directive)};
}

/// \brief String overload of `load_model<T>()` for in-memory documents.
///
/// \tparam T Destination type (needs a `from_value` overload).
/// \param map Source map the text is stored in.
/// \param name Display name recorded for diagnostics.
/// \param text Document text, including any directive line.
/// \returns The converted model plus warnings, or all
///   load/validation/conversion errors.
template <class T>
[[nodiscard]] std::expected<loaded_model<T>, diagnostics>
load_model(source_map &map, std::string name, std::string text) {
  auto doc = load(map, std::move(name), std::move(text));
  if (!doc)
    return std::unexpected(std::move(doc.error()));

  auto model = from_value<T>(doc->contents);
  if (!model)
    return std::unexpected(diagnostics{std::move(model.error())});

  return loaded_model<T>{
      std::move(*model), std::move(doc->warnings), std::move(doc->directive)};
}

/// \brief Verifies and converts with full error aggregation.
///
/// Same as `load_model<T>()`, but the final step uses `from_value_all<T>()`
/// so multiple conversion errors are all reported.
///
/// \tparam T Destination type (needs a `from_value_all` overload).
/// \param map Source map both files are stored in.
/// \param document `.orchard` document to load.
/// \returns The converted model plus warnings, or all
///   load/validation/conversion errors.
template <class T>
[[nodiscard]] std::expected<loaded_model<T>, diagnostics>
load_model_all(source_map &map, const file_path &document) {
  auto doc = load(map, document);
  if (!doc)
    return std::unexpected(std::move(doc.error()));

  auto model = from_value_all<T>(doc->contents);
  if (!model)
    return std::unexpected(std::move(model.error()));

  return loaded_model<T>{
      std::move(*model), std::move(doc->warnings), std::move(doc->directive)};
}

/// \brief String overload of `load_model_all<T>()` for in-memory documents.
///
/// \tparam T Destination type (needs a `from_value_all` overload).
/// \param map Source map the text is stored in.
/// \param name Display name recorded for diagnostics.
/// \param text Document text, including any directive line.
/// \returns The converted model plus warnings, or all
///   load/validation/conversion errors.
template <class T>
[[nodiscard]] std::expected<loaded_model<T>, diagnostics>
load_model_all(source_map &map, std::string name, std::string text) {
  auto doc = load(map, std::move(name), std::move(text));
  if (!doc)
    return std::unexpected(std::move(doc.error()));

  auto model = from_value_all<T>(doc->contents);
  if (!model)
    return std::unexpected(std::move(model.error()));

  return loaded_model<T>{
      std::move(*model), std::move(doc->warnings), std::move(doc->directive)};
}

/// \brief `load_model<T>()` with a custom-directive resolver.
///
/// Equivalent to the resolver `load()` overload followed by
/// `from_value<T>()`.
///
/// \tparam T Destination type (needs a `from_value` overload).
/// \param map Source map both files are stored in.
/// \param document `.orchard` document to load.
/// \param resolve_custom Host callback that maps a directive tag to a schema.
/// \returns The converted model plus warnings, or all
///   load/validation/conversion errors.
template <class T>
[[nodiscard]] std::expected<loaded_model<T>, diagnostics>
load_model(source_map &map, const file_path &document,
           const custom_directive_resolver &resolve_custom) {
  auto doc = load(map, document, resolve_custom);
  if (!doc)
    return std::unexpected(std::move(doc.error()));

  auto model = from_value<T>(doc->contents);
  if (!model)
    return std::unexpected(diagnostics{std::move(model.error())});

  return loaded_model<T>{
      std::move(*model), std::move(doc->warnings), std::move(doc->directive)};
}

/// \brief String overload of `load_model<T>()` with a resolver.
///
/// \tparam T Destination type (needs a `from_value` overload).
/// \param map Source map the text is stored in.
/// \param name Display name recorded for diagnostics.
/// \param text Document text, including any directive line.
/// \param resolve_custom Host callback that maps a directive tag to a schema.
/// \returns The converted model plus warnings, or all
///   load/validation/conversion errors.
template <class T>
[[nodiscard]] std::expected<loaded_model<T>, diagnostics>
load_model(source_map &map, std::string name, std::string text,
           const custom_directive_resolver &resolve_custom) {
  auto doc = load(map, std::move(name), std::move(text), resolve_custom);
  if (!doc)
    return std::unexpected(std::move(doc.error()));

  auto model = from_value<T>(doc->contents);
  if (!model)
    return std::unexpected(diagnostics{std::move(model.error())});

  return loaded_model<T>{
      std::move(*model), std::move(doc->warnings), std::move(doc->directive)};
}

/// \brief `load_model_all<T>()` with a custom-directive resolver.
///
/// \tparam T Destination type (needs a `from_value_all` overload).
/// \param map Source map both files are stored in.
/// \param document `.orchard` document to load.
/// \param resolve_custom Host callback that maps a directive tag to a schema.
/// \returns The converted model plus warnings, or all
///   load/validation/conversion errors.
template <class T>
[[nodiscard]] std::expected<loaded_model<T>, diagnostics>
load_model_all(source_map &map, const file_path &document,
               const custom_directive_resolver &resolve_custom) {
  auto doc = load(map, document, resolve_custom);
  if (!doc)
    return std::unexpected(std::move(doc.error()));

  auto model = from_value_all<T>(doc->contents);
  if (!model)
    return std::unexpected(std::move(model.error()));

  return loaded_model<T>{
      std::move(*model), std::move(doc->warnings), std::move(doc->directive)};
}

/// \brief String overload of `load_model_all<T>()` with a resolver.
///
/// \tparam T Destination type (needs a `from_value_all` overload).
/// \param map Source map the text is stored in.
/// \param name Display name recorded for diagnostics.
/// \param text Document text, including any directive line.
/// \param resolve_custom Host callback that maps a directive tag to a schema.
/// \returns The converted model plus warnings, or all
///   load/validation/conversion errors.
template <class T>
[[nodiscard]] std::expected<loaded_model<T>, diagnostics>
load_model_all(source_map &map, std::string name, std::string text,
               const custom_directive_resolver &resolve_custom) {
  auto doc = load(map, std::move(name), std::move(text), resolve_custom);
  if (!doc)
    return std::unexpected(std::move(doc.error()));

  auto model = from_value_all<T>(doc->contents);
  if (!model)
    return std::unexpected(std::move(model.error()));

  return loaded_model<T>{
      std::move(*model), std::move(doc->warnings), std::move(doc->directive)};
}

} // namespace orchard::dot
