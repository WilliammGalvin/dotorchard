# Changelog

## 1.0.0 - 2026-12-04

### Added

- Schema declaration syntax: fields declare their type with `name: type`,
  a trailing `?` marks the field optional, and nested fields are declared
  directly (replaces the `type`, `required`, and nested `fields` keys).
  Bare `name: type` fields are now required.
- Stable 1.0 compatibility policy and version header.
- Directive-based loading pipeline: `load()` / `load_model<T>()` /
  `load_model_all<T>()` (file and string overloads) resolve the schema
  from the document's `@schema` / `@no-schema` / `@contained` directive
  or the sibling `<stem>.schema.orchard` fallback, failing closed with
  `missing_schema` when nothing resolves. No schema is ever passed
  explicitly; unvalidated `parse_as<T>` / `load_as<T>` helpers do not
  exist (raw `load_path` / `parse_string` / `parse_source` remain for
  schemas, tests, and roundtrips).
- `loaded_document{contents, warnings}` and
  `loaded_model<T>{model, warnings}` results, with a `redundant_directive`
  warning (severity `warning`, load still succeeds) when `@schema` names
  the sibling schema the loader would find without a directive.
- `contents` sorted-key view over the document root (`get()` /
  `contains()` / `size()` / `empty()`, assert-guarded `operator[]`,
  sorted iteration, order-preserving `set()` / `erase()`), with implicit
  conversion back to `const value &` for `write()` and `from_value<T>()`.
- `orchard_dot_generate_header()` CMake helper: declare a schema and the
  header is generated at build time (installed packages get it via
  `find_package(orchard-dot)`; the `orchard-dot-gen` executable is
  exported).
- `orchard-dot-gen` schema-to-struct generator with `from_value<T>` and
  `from_value_all<T>` overloads. Struct generation covers nested tables,
  lists of tables, lists of lists, optional fields, `any`, and `number`,
  with keyword-safe and collision-safe names. End-to-end build check
  compiles and runs generated code.
- `from_value_all<T>` and `load_model_all<T>` for aggregated conversion errors.
- CLI `--check` mode for validation without output; both CLIs are
  hand-rolled with no third-party dependencies and build everywhere.
- ASan/UBSan CI job and `.clang-format` configuration.
- Installed-package consumer build in CI.
- `CONTRIBUTING.md` and `SECURITY.md`.
- `examples/` directory with one runnable file per schema-inclusion mode
  (sibling default, `@schema`, `@no-schema`, `@contained`).

### Fixed

- Guard against empty token streams in the public parser API.
- Floating-point parsing and writing on libc++ platforms, including macOS.

## 0.3.0 - 2026-11-30

### Added

- `orchard-dot-gen` schema-to-struct generator.
- Generated `from_value<T>` overloads compatible with `load_verified` and `load_model<T>`.
- Struct generation for nested tables, lists of tables, lists of lists, optional fields, `any`, and `number`.
- Keyword-safe and collision-safe generated names.
- End-to-end build check that compiles and runs generated code.

## 0.2.1 - 2026-11-30

### Fixed

- Floating-point parsing and writing on libc++ platforms, including macOS.
- Added regression coverage for out-of-range floating-point literals.

## 0.2.0 - 2026-11-30

### Added

- String constraints: `min_length` and `max_length`.
- List constraints: `min_items`, `max_items`, and `unique`.
- `duplicate_item` validation diagnostic.
- `number` schema type accepting integers and floats.
- `any` schema type accepting every value kind.
- `table_reader::finish_all()` for aggregated conversion diagnostics.
- CI now runs on the `develop` branch as well as `main`.

## 0.1.0 - 2026-11-30

First release.

### Added

- `.orchard` lexer, parser, and writer.
- Insertion-ordered `value` and `table` model with source spans.
- Rich diagnostics with file, line, column, and source snippets.
- Schema parsing and validation with:
  - required fields
  - defaults
  - integer and float ranges
  - `one_of` constraints
  - nested tables
  - lists of scalar values
  - lists of tables
  - `allow_unknown` for open tables
- File-to-model pipeline:
  - `load_verified`
  - `load_model<T>`
  - `parse_as<T>` and `load_as<T>`
- Typed conversion helpers:
  - `from_value<T>`
  - `to_value`
  - `table_reader`
  - `table_builder`
- CLI example that validates a document against a schema and prints all errors.
- CMake install and package configuration for `orchard::dot`.
- Test coverage for the base, model, schema, syntax, pipeline, and CLI layers.
- GitHub Actions CI for Linux, macOS, and Windows.
