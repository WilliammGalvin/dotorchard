# AGENTS.md

## Project

C++23 library (`orchard::dot`, CMake target `orchard_dot` / alias `orchard::dot`) for parsing, writing, and validating the `.orchard` config format. The `orchard_dot`, `orchard_codegen`, and `orchard_lsp` libraries have no third-party dependencies; GTest is only for tests. The `example` CLI is hand-rolled and builds everywhere. The `dotorchard` CLI is petal-powered (POSIX-only; petal comes from `PETAL_SOURCE_DIR`, an installed package, or automatic FetchContent). The project is at 1.0; see `COMPATIBILITY.md` before changing public API, format, schema semantics, or generated-code shape.

- `include/orchard/dot/{base,model,syntax,schema}/` — public headers; `src/` mirrors that layout.
- `base`: source spans, source files/maps, diagnostics, file I/O.
- `model`: `value`/`table` (insertion-ordered), conversions, `table_reader`, `table_builder`, and typed loading in `convert.hpp` / `load.hpp`.
- `schema`: schema model, defaults, validation, and the directive-based `load` / `load_model<T>` pipeline.
- `syntax`: lexer, parser, writer.
- `tools/dotorchard`: the single `dotorchard` CLI (`validate`, `gen`, `lsp`).
- `tools/gen`: the reusable generator behind `dotorchard gen` (internal `orchard_codegen` target, generates C++ structs and `from_value<T>` overloads).
- `tools/lsp`: the dependency-free stdio language server behind `dotorchard lsp` (internal `orchard_lsp` target, push diagnostics). Editor clients live in `editors/vscode` (diagnostics + TextMate grammar) and `editors/neovim` (lsp setup + syntax + vimdoc).
- `benchmarks/`: condensed benchmark record (report, chart, doc-ready numbers, small fixtures) so docs can reference where the test suite took place; the full runnable harness lives at `../dotorchard-benchmark`.
- `<orchard/dot.hpp>` pulls in the model/load/schema/writer APIs but not the lexer or parser headers. Include those explicitly when needed.

## Build and run

```sh
cmake -B build
cmake --build build
./build/examples/example examples/cherry.orchard
./build/examples/example --check examples/cherry.orchard
./build/tools/dotorchard/dotorchard validate examples/cherry.orchard
./build/tools/dotorchard/dotorchard gen examples/cherry.schema.orchard --name cherry -o cherry.hpp
```

`dotorchard` is petal-powered (POSIX-only): a local petal checkout
(`-DPETAL_SOURCE_DIR=../petal`), an installed petal package, or automatic
FetchContent (`v1.1.0`, needs network) provides it. The target is skipped
on Windows, where the library and tests still build.

- Options default to ON only when this is the top-level project: `ORCHARD_DOT_BUILD_TESTS`, `ORCHARD_DOT_BUILD_EXAMPLES`, `ORCHARD_DOT_BUILD_TOOLS`, `ORCHARD_DOT_INSTALL`.
- To iterate on only the library: `cmake --build build --target orchard_dot`.
- Tests need network on first configure if GTest is not installed: `tests/CMakeLists.txt` uses `FetchContent` for googletest v1.15.2.
- Run tests with `ctest --test-dir build` (optionally `-R <regex>`). Tests are registered via `orchard_add_tests()` with `DISCOVERY_MODE PRE_TEST`; a new test file must be added there and its subdirectory added to `tests/CMakeLists.txt`.
- `orchard_test_support` sets `ORCHARD_TEST_DATA_DIR` to the `tests/` source root; use paths such as `valid/cherry.orchard` with `fixture_path()`.

## Current state / traps

- Tests are wired for `base`, `model`, `schema`, `syntax`, `integration`, and `codegen`. Fixtures live under `tests/{valid,invalid,schema}` and are accessed via `fixture_path()`.
- Schema support is implemented for flat `name: type` / `name: type?` declarations with `string`, `timestamp` (RFC 3339 date-time stored as a string), `int`, `float`, `number`, `bool`, `list`, and `table`, including `required`, `default`, `min`/`max`, string length limits, list size/uniqueness constraints, `of`, `one_of`, nested tables, lists of tables, and `allow_unknown`. Top-level `@type NAME BASE [constraints]` aliases (chains allowed; field wins per key, use-site `fields` replaces wholesale) and `@enum NAME { ... }` string enums (desugared to `string` + `one_of`) may be prefixed with `pub`; `of` accepts builtin names only. Schemas compose with `@import "path";` (full) or `@import { a, b } from "path";` (selective over `pub` top-level fields, aliases, and enums; private by default); imports are transitive, collisions are errors, and cycles report `import_cycle`.
- `load` returns `loaded_document{contents, warnings}` with defaults applied, resolving the schema from the directive/sibling. `contents` is a sorted-key view over the document root (`get()` / `contains()` / `size()` / `empty()` keyed reads, byte-order `operator[]` and iteration, order-preserving `set()` / `erase()`); `write(doc->contents)` and `from_value<T>(doc->contents)` keep working through the implicit `const value &` conversion, and the raw root is `contents.root()`. `load_model<T>` / `load_model_all<T>` return `loaded_model<T>{model, warnings}` via `from_value<T>` / `from_value_all<T>`. The first warning is `redundant_directive` (severity `warning`, load still succeeds) when `@schema` names the sibling file. `has_errors()` ignores warnings; parser failures are a single `diagnostic` wrapped into the vector. File and string overloads exist for all three. Raw `load_path` / `parse_string` / `parse_source` parse without validation (for schemas, tests, roundtrips).
- Directives other than `@schema` and `@no-schema` are custom tags: `parse_document` records them in `schema_directive::tag` (without `@`) as `schema_directive_kind::custom`. The `load` overloads taking a `custom_directive_resolver` (returning `std::expected<std::optional<schema>, diagnostics>`) defer tag linking to the host; without a resolver, or when it returns `nullopt`, a custom tag fails closed with `unresolved_directive` and never falls back to a sibling, while a host error result propagates the host's diagnostics. `loaded_document` / `loaded_model<T>` keep the directive for `write_document()`; schema files starting with a directive fail with `directive_in_schema`; `add_file()` strips a leading UTF-8 BOM; the example CLI accepts `-` for stdin and re-emits directives on print.
- `dotorchard gen` emits one header with generated structs and ADL-discoverable `from_value` / `from_value_all` overloads, or declare schemas with `orchard_dot_generate_header()` to generate at build time. Non-required fields become `std::optional`, nested tables/lists of tables become nested structs, and table-level `allow_unknown` is preserved.
- `dotorchard` is petal-powered (POSIX-only; skipped on Windows): `dotorchard validate [-v] [-r] [-l N] (<document.orchard> | <schema.orchard> | -)` checks documents and schemas (exit 0 silent on success, 1 with rendered diagnostics on failure, 2 on usage errors; verbose prints the loaded document with defaults, or `<path>: valid schema` for schemas); `-r`/`--recursive` validates every `.orchard` file under a directory with a summary (`-l`/`--levels N` caps directory levels at N, 1 = top dir only, implies `-r`); `dotorchard gen` takes (`--name`, `--namespace`, `-o/--output`); `dotorchard lsp [--stdio]` runs the language server. Petal renders help/version and handles combined shorts (`-rv`), `--opt=val`, and `-h` anywhere. `example [--check]` stays hand-rolled the same way.
- CI lives at `.github/workflows/ci.yml` and runs build, tests, install, installed-package consumer build, and ASan/UBSan. Release binaries for POSIX systems are built by `.github/workflows/release.yml`. `.clang-format` exists; there is no enforced linter config.

## Implementation conventions

- Parse failures are reported as `std::expected<T, diagnostic>`; schema and validation failures use `std::expected<T, diagnostics>` or a `diagnostics` vector. Build diagnostics with `make_error`/`diag_code`; render single diagnostics with `render` and lists with `render_all`.
- `source_span` stores file/offset ranges, so `source_map` text must outlive values and diagnostics. Diagnostics and values carry spans back to the original source; keep that intact when adding parser/writer code.
- `value::kind()` maps directly to the variant index in `value.hpp`; do not reorder the variant alternatives. The default `value` is an empty table.
- `table` preserves insertion order and rejects duplicate keys on insert. Writing requires a table root, identifier keys, and finite floats.
- `load_path` rejects paths whose extension is not exactly `.orchard`.
- Library code is compiled with `-Wall -Wextra -Wpedantic -Wconversion`; keep new code warning-clean. `.clang-format` exists; there is no enforced linter config.
