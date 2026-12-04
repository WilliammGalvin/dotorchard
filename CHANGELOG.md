# Changelog

## Unreleased

### Changed

- Single directive-based pipeline: `load(map, doc)` (file and string
  overloads) replaces both `load_verified(map, doc, schema)` and
  `load_auto(map, doc)`. The schema always comes from the document's
  `@schema` / `@no-schema` / `@contained` directive or the sibling
  `<stem>.schema.orchard` fallback. `load_model<T>` and
  `load_model_all<T>` likewise take only the document (file and string
  overloads) and no longer accept an explicit schema path.
- Removed unvalidated typed helpers `parse_as<T>` and `load_as<T>`;
  use `from_value<T>` on a `load()` result (or `load_model<T>`) so every
  document goes through validation. Raw `load_path` / `parse_string` /
  `parse_source` remain as low-level primitives for schemas, tests, and
  roundtrips.
- `load()` now returns `loaded_document{contents, warnings}` and
  `load_model<T>` / `load_model_all<T>` return `loaded_model<T>{model,
  warnings}` so warnings have a channel on success. New `make_warning()`
  helper and `redundant_directive` warning (severity `warning`, load still
  succeeds) when `@schema` names the sibling schema the loader would find
  without a directive. The example CLI prints warnings to stderr.
- New `contents` view (`model/contents.hpp`): `loaded_document` holds
  `contents contents` instead of a plain `value`, with sorted-key access
  via `get()` / `operator[]` / iteration and order-preserving `set()` /
  `erase()`. `write(doc->contents)` and `from_value<T>(doc->contents)` keep
  working through the implicit `const value &` conversion; the raw root is
  `contents.root()`. The pointer-based `sorted_fields()` helpers stay for
  existing callers.
- `codegen_consumer` test helper takes a single document path.
- New `orchard_dot_generate_header()` CMake helper: declare a schema and
  the header is generated at build time (installed packages get it via
  `find_package(orchard-dot)`; the `orchard-dot-gen` executable is now
  exported).
- Removed the petal CLI dependency: `example` and `orchard-dot-gen` are
  hand-rolled again with no third-party dependencies and build everywhere.
  `example` also accepts `-h`/`--help`. The in-repo `docs/` site sources
  moved to a separate repo (CI docs job removed).

## 1.0.0 - 2026-12-01

### Added

- Schema declaration syntax: fields declare their type with `name: type`,
  a trailing `?` marks the field optional, and nested fields are declared
  directly (replaces the `type`, `required`, and nested `fields` keys).
  Bare `name: type` fields are now required.
- Stable 1.0 compatibility policy and version header.
- `from_value_all<T>` and `load_model_all<T>` for aggregated conversion errors.
- Generated `from_value_all<T>` overloads in `orchard-dot-gen`.
- CLI `--check` mode for validation without output.
- Generate-list-of-list typing as nested vectors.
- ASan/UBSan CI job and `.clang-format` configuration.
- Installed-package consumer build in CI.
- `CONTRIBUTING.md` and `SECURITY.md`.
- Schema directives: `@schema`, `@no-schema`, and `@contained` declare how a
  document's schema is resolved, with a sibling `<stem>.schema.orchard`
  fallback that fails closed with `missing_schema` when nothing resolves.
- `load_auto` entry point (file and string overloads) implementing the
  directive/sibling resolution; the example CLI takes a single document path.
- `examples/` directory (renamed from `example/`) with one runnable file per
  schema-inclusion mode.

### Fixed

- Guard against empty token streams in the public parser API.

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
