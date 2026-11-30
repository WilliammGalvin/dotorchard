# Changelog

## Unreleased

### Added

- String constraints: `min_length` and `max_length`.
- List constraints: `min_items`, `max_items`, and `unique`.
- `duplicate_item` validation diagnostic.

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
