# Changelog

## 2.0.0 - 2026-12-06

### Removed

- The `any` schema type. Schemas have no wildcard type anymore: declare the
  actual shape, or use a `string` field and parse the contents host-side.
  `any` in a schema now fails with an `unknown type` error.

- The `@contained` directive and its embedded-schema loading path
  (`schema_directive_kind::contained`, `token_type::directive_contained`,
  and the token-level `schema { ... }` block extraction). A document
  starting with `@contained` now parses as a host-defined custom tag with
  `tag == "contained"`, and `load()` fails with `unresolved_directive` and
  the message `"@contained was removed in 2.0.0; move the embedded schema
  to a .schema.orchard file"`. Move the embedded schema block to a sibling
  `<stem>.schema.orchard` file and drop the directive to migrate.
- The top-level `fields { ... }` wrapper in schema files. Schemas declare
  fields flat (`name: type;`), with `allow_unknown = true;` still allowed
  at the root. A schema starting with `fields {` fails with an
  `invalid_schema` diagnostic explaining the removal. Drop the wrapper (and
  de-indent one level) to migrate.

### Added

- Schema composition with `@import`: `@import "path";` merges every `pub`
  top-level field of the target schema, while
  `@import { a, b } from "path";` selects exactly the named fields (each
  must exist and be `pub`; everything else is private by default).
  `@import` is schema-only (`@import` in a document fails with a dedicated
  message). Imports resolve relative to the importing file, are
  transitive, never silently override (collisions are `invalid_schema`
  errors), and report cycles with the new `import_cycle` diagnostic.

- Schema type aliases and string enums: `@type NAME BASE [constraints]`
  declares a reusable alias (BASE is a builtin or another alias; chains are
  allowed) and `@enum NAME { member, ... }` declares a string enum. Both
  accept a leading `pub` for imports, share the top-level namespace with
  fields (collisions are `invalid_schema`), reject builtin type names, and
  are top-level only. Aliases merge under a use-site field's own definition
  (the field wins per key; a use-site `fields` table replaces the alias's
  wholesale); enums desugar to `string` + `one_of`, so defaults, validation,
  codegen (`std::string`), and models use the existing string path. `of` in
  lists still accepts builtin type names only, not aliases or enums. A
  document starting with `@type`/`@enum` fails with the same dedicated
  "schema files only" message as `@import`.

- Host-defined custom directive tags (e.g. `@cherry`): any `@tag` other
  than `@schema` and `@no-schema` is parsed as
  `schema_directive_kind::custom` with the tag in `schema_directive::tag`.
  The `load()`, `load_model<T>()`, and `load_model_all<T>()` overloads
  taking a `custom_directive_resolver` defer linking to the host. The
  resolver returns `std::expected<std::optional<schema>, diagnostics>`:
  a schema links the document, `std::nullopt` fails closed with
  `unresolved_directive` (never falling back to a sibling schema), and an
  error result propagates the host's diagnostics. `loaded_document` and
  `loaded_model<T>` keep the directive for re-emitting.
- `write_document()` serializes a document with its directive preamble so
  the output reloads through `load()`. The example CLI prints
  via `write_document()` and accepts `-` to read the document from stdin.
- New `directive_in_schema` diagnostic: schema files starting with a
  document directive fail with a dedicated error instead of a generic
  parse error.
- Leading UTF-8 byte-order marks are stripped when files are loaded, so
  BOM-prefixed files parse normally.
- `timestamp` schema type for RFC 3339 date-times
  (`YYYY-MM-DDTHH:MM:SS[.frac](Z|±HH:MM)`, lowercase `t`/`z` accepted),
  stored as strings. Non-string values fail with `type_mismatch`; badly
  shaped strings fail with the new `invalid_timestamp` diagnostic.
  `min`/`max` stay numeric-only, `min_length`/`max_length` apply to the
  underlying string bytes, and codegen maps `timestamp` to `std::string`.
- `is_orchard_path()` helper for the (exact, case-sensitive) `.orchard`
  extension check, shared by `load_path()`, `load_schema()`, and `load()`.
- `orchard-dot-lsp` language server plus VSCode and Neovim clients
  (`editors/`): push diagnostics and syntax highlighting driven by the
  same loader the CLI uses.
- `orchard` command-line interface (installed on `PATH`): `orchard
  validate` checks documents and `*.schema.orchard` schemas (silent on
  success, rendered diagnostics and exit 1 on failure, exit 2 on usage
  errors; `-` reads stdin), and `orchard gen` mirrors `orchard-dot-gen`.
  The CLI is built on petal from a declarative `orchard.cli.orchard`
  spec (needs `PETAL_SOURCE_DIR` or an installed petal; otherwise the
  target is skipped and the hand-rolled `example` CLI covers validation).

## 1.0.0 - 2026-12-04

First stable release. See the [compatibility policy](COMPATIBILITY.md) and
the migration notes below when upgrading from 0.3.0.

### Upgrading from 0.3.0

- Replace `type` and `required` keys with `name: type` for required fields or
  `name: type?` for optional fields. Declare nested fields directly in the
  field's block instead of under a nested `fields` key.
- Replace `load_verified()` with `load()`. Pass only the document to
  `load()` and `load_model<T>()`; use a schema directive or place
  `<stem>.schema.orchard` next to the file. The example CLI also takes only
  the document path and now lives under `examples/`.
- Read `load()` results through `doc->contents` and typed results through
  `result->model`. Both expose a `warnings` vector on success.
- Replace `parse_as<T>()` and `load_as<T>()` with `load_model<T>()`.
  `load_path()`, `parse_string()`, and `parse_source()` still parse without
  validation.

### Added

- Schema directives: `@schema "path"`, `@no-schema`, and `@contained`.
  A host-defined `@tag` (custom directive) is also accepted and resolved
  through a `custom_directive_resolver`.
  File and string loads report `missing_schema` when a required schema
  cannot be found.
- A `redundant_directive` warning when `@schema` points at the schema the
  loader would have found anyway. Warnings don't fail the load.
- `contents`, a view that iterates keys in sorted order and can be passed
  directly to `write()` and `from_value<T>()`.
- `from_value_all<T>()` and `load_model_all<T>()`, which report every
  conversion error instead of only the first. `orchard-dot-gen` now
  generates `from_value_all` overloads.
- `orchard_dot_generate_header()` for build-time code generation. Installed
  packages expose the helper and export the generator when tools are built.
- `--check` flag on the example CLI to validate without printing, and
  `-h`/`--help` support.
- Version macros in `<orchard/dot/version.hpp>`.
- CI checks with ASan/UBSan and an installed-package consumer build.

### Fixed

- The public parser API now handles an empty token stream safely.

## 0.3.0 - 2026-11-30

### Added

- `orchard-dot-gen`, which generates C++ structs from a schema.
- Generated `from_value<T>` overloads that work with `load_verified()` and
  `load_model<T>()`.
- Struct generation for nested tables, lists of tables, lists of lists,
  optional fields, `any`, and `number`.
- Generated names that avoid C++ keywords and collisions.
- A build test that compiles and runs generated code.

## 0.2.1 - 2026-11-30

### Fixed

- Floating-point parsing and writing with libc++, including on macOS.
- Regression tests for out-of-range floating-point literals.

## 0.2.0 - 2026-11-30

### Added

- String constraints: `min_length` and `max_length`.
- List constraints: `min_items`, `max_items`, and `unique`.
- `duplicate_item` diagnostic.
- `number` schema type, which accepts integers and floats.
- `any` schema type, which accepts any value.
- `table_reader::finish_all()`, which reports every conversion error.
- CI runs on the `develop` branch as well as `main`.

## 0.1.0 - 2026-11-30

First release.

### Added

- `.orchard` lexer, parser, and writer.
- `value` and `table` types that preserve key order and source locations.
- Diagnostics with file, line, column, and the offending source line.
- Schema parsing and validation, supporting:
  - required fields
  - defaults
  - integer and float ranges
  - `one_of` constraints
  - nested tables
  - lists of scalar values
  - lists of tables
  - `allow_unknown` for open tables
- Schema-validated loading with `load_verified()` and `load_model<T>()`;
  parse-and-convert helpers `parse_as<T>()` and `load_as<T>()`.
- Conversion helpers: `from_value<T>`, `to_value`, `table_reader`, and
  `table_builder`.
- An example CLI that validates a document against a schema and prints every
  error.
- CMake install and package configuration for `orchard::dot`.
- Tests for the base, model, schema, syntax, pipeline, and CLI layers.
- GitHub Actions CI on Linux, macOS, and Windows.
