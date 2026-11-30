# AGENTS.md

## Project

C++23 library (`orchard::dot`, CMake target `orchard_dot` / alias `orchard::dot`) for parsing, writing, and validating the `.orchard` config format. No third-party runtime dependencies; GTest is only for tests.

- `include/orchard/dot/{base,model,syntax,schema}/` — public headers; `src/` mirrors that layout.
- `base`: source spans, source files/maps, diagnostics, file I/O.
- `model`: `value`/`table` (insertion-ordered), conversions, `table_reader`, `table_builder`, and typed loading in `convert.hpp` / `load.hpp`.
- `schema`: schema model, defaults, validation, and the `load_verified` / `load_model<T>` pipeline.
- `syntax`: lexer, parser, writer.
- `<orchard/dot.hpp>` pulls in the model/load/schema/writer APIs but not the lexer or parser headers. Include those explicitly when needed.

## Build and run

```sh
cmake -B build
cmake --build build
./build/example/example example/cherry.schema.orchard example/cherry.orchard
```

- Options default to ON only when this is the top-level project: `ORCHARD_DOT_BUILD_TESTS`, `ORCHARD_DOT_BUILD_EXAMPLES`, `ORCHARD_DOT_INSTALL`.
- To iterate on only the library: `cmake --build build --target orchard_dot`.
- Tests need network on first configure if GTest is not installed: `tests/CMakeLists.txt` uses `FetchContent` for googletest v1.15.2.
- Run tests with `ctest --test-dir build` (optionally `-R <regex>`). Tests are registered via `orchard_add_tests()` with `DISCOVERY_MODE PRE_TEST`; a new test file must be added there and its subdirectory added to `tests/CMakeLists.txt`.
- `orchard_test_support` sets `ORCHARD_TEST_DATA_DIR` to `tests/data`, but fixtures currently live under `tests/valid`, `tests/invalid`, etc. Use paths like `../valid/cherry.orchard` or update that definition.

## Current state / traps

- The test tree is under construction: many files under `tests/` are zero-byte placeholders. `tests/base`, `tests/model`, `tests/schema`, and `tests/integration` are wired; the syntax test directory is not. Do not assume unused fixture content is meaningful.
- Schema support is implemented for `string`, `int`, `float`, `bool`, `list`, and `table`, including `required`, `default`, `min`/`max`, `of`, `one_of`, nested `fields`, and `allow_unknown`. Lists of tables are deliberately unsupported.
- `load_verified` returns the validated document with defaults applied. `load_model<T>` additionally calls `from_value<T>`. Schema and validation failures are returned as `diagnostics`; parser failures are a single `diagnostic` wrapped into that vector.
- The CLI is `example <schema.orchard> <document.orchard>` and prints `render_all` diagnostics on failure.

## Implementation conventions

- Parse failures are reported as `std::expected<T, diagnostic>`; schema and validation failures use `std::expected<T, diagnostics>` or a `diagnostics` vector. Build diagnostics with `make_error`/`diag_code`; render single diagnostics with `render` and lists with `render_all`.
- `source_span` stores file/offset ranges, so `source_map` text must outlive values and diagnostics. Diagnostics and values carry spans back to the original source; keep that intact when adding parser/writer code.
- `value::kind()` maps directly to the variant index in `value.hpp`; do not reorder the variant alternatives. The default `value` is an empty table.
- `table` preserves insertion order and rejects duplicate keys on insert. Writing requires a table root, identifier keys, and finite floats.
- `load_path` rejects paths whose extension is not exactly `.orchard`.
- Library code is compiled with `-Wall -Wextra -Wpedantic -Wconversion`; keep new code warning-clean. There is no clang-format, linter, or CI config in the repo—match the existing 2-space style.
