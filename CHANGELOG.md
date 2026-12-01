# Changelog

## 1.0.0 - 2026-12-01

### Added

- Stable 1.0 compatibility policy and version header.
- `from_value_all<T>` and `load_model_all<T>` for aggregated conversion errors.
- Generated `from_value_all<T>` overloads in `orchard-dot-gen`.
- CLI `--check` mode for validation without output.
- Generate-list-of-list typing as nested vectors.
- ASan/UBSan CI job and `.clang-format` configuration.
- Installed-package consumer build in CI.
- `CONTRIBUTING.md` and `SECURITY.md`.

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

### Current limitations

- No `null`, date/time, or multiline string types.
- Comments and original formatting are not preserved by the writer.
- Syntax parsing stops at the first error.
- Typed conversion is handwritten; there is no schema-to-struct code generation.
