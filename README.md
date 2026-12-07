# dot.orchard

[![CI](https://github.com/WilliammGalvin/dotorchard/actions/workflows/ci.yml/badge.svg)](https://github.com/WilliammGalvin/dotorchard/actions/workflows/ci.yml)

dot.orchard is a configuration format and a dependency-free C++23 library for
parsing, validating, and writing `.orchard` files. I built it for project
manifests, where a misspelled setting should fail at startup instead of going
unnoticed.

The loader requires a schema unless the document explicitly opts out.
It fills in defaults and reports validation errors together, with source
locations. The same schema can generate the C++ structs your application uses.

## What validation looks like

Put `cherry.schema.orchard` next to `cherry.orchard`. The loader finds the
schema by filename:

```text
# cherry.schema.orchard
version: int;
opt_level: int? { min = 0; max = 3; default = 2; }
```

```text
version = 1.0;
opt_levle = 3;
```

Both errors are reported in one load:

```text
cherry.orchard:1:11: error: 'version': expected int, found float [type_mismatch]
 1 | version = 1.0;
   |           ^^^

cherry.orchard:2:1: error: unknown key 'opt_levle' [unknown_key]
 2 | opt_levle = 3;
   | ^^^^^^^^^
```

Replace the document with `version = 1;` and it loads with `opt_level = 2`.

## Build and run

Requires CMake 3.23+ and a C++23 compiler. Building the tests downloads
GoogleTest if it isn't installed; set `-DORCHARD_DOT_BUILD_TESTS=OFF` to
build without tests.

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/examples/example examples/cherry.orchard
```

The example CLI prints the loaded document, including defaults and its
directive (so the output reloads as-is), and reads from standard input
when given `-` instead of a path. Add `--check` to check the document
without printing it. See [examples](examples/README.md) for each way to
load a document.

For everyday use, install `dotorchard` (`cmake --install build`; petal-powered
and POSIX-only — petal is fetched automatically, or point `PETAL_SOURCE_DIR`
at a checkout) and validate
with `dotorchard validate <file.orchard>` (documents and `*.schema.orchard`
schemas alike, silent on success; `-v`/`--verbose` prints the loaded document,
or `<path>: valid schema` for schemas) or generate headers with
`dotorchard gen`. Run `dotorchard lsp` to start the language server.

## Use in Rust

The [`bindings/rust`](bindings/rust) directory holds a pure-Rust port of the
library (crate `dotorchard`, zero dependencies beyond the standard library):

```toml
[dependencies]
dotorchard = { path = "<checkout>/bindings/rust" }
```

```rust
use dotorchard::{SourceMap, load, render_all};
use std::path::Path;

let mut map = SourceMap::new();
match load(&mut map, Path::new("examples/cherry.orchard")) {
    Ok(doc) => println!("version loaded"),
    Err(errors) => eprintln!("{}", render_all(&errors, &map)),
}
```

See [bindings/rust/README.md](bindings/rust/README.md) for the full API
map and the intentional divergences from the C++ API. CMake ignores the
Rust directory, and the crate needs no network access beyond the Rust
toolchain itself (`cargo test` runs the ported suite, including the shared
fixtures under `tests/` and `examples/`).

## Use in C++

Add the checkout with `add_subdirectory(dotorchard)`, or install it with
`cmake --install build --prefix <prefix>` and use
`find_package(orchard-dot CONFIG REQUIRED)` in your project. Set
`CMAKE_PREFIX_PATH` to the install prefix if CMake can't find the package.
In either case, link against `orchard::dot`.

```cpp
#include <iostream>
#include <orchard/dot.hpp>

int main() {
  using namespace orchard::dot;
  source_map sources;
  auto doc = load(sources, "examples/cherry.orchard");
  if (!doc) {
    std::cerr << render_all(doc.error(), sources);
    return 1;
  }
  std::cerr << render_all(doc->warnings, sources);
  for (const auto &field : doc->contents)
    std::cout << field.key << '\n';
}
```

Keep the `source_map` alive while using the result or rendering diagnostics.
`contents.get("name")` looks up a field by key. Iteration follows byte order
by key; `write(doc->contents)` retains insertion order and returns either
the serialized text or a diagnostic. `write_document(doc->directive,
doc->contents)` additionally re-emits the directive so the output reloads
through `load()`.

### Generate a typed model

`dotorchard gen` produces C++ structs and converters from a schema. Required
fields become members, optional fields become `std::optional`, and tables
get their own structs. Enable `ORCHARD_DOT_BUILD_TOOLS` before
`add_subdirectory` if you're building the library as a dependency.

With `cherry.schema.orchard` in your CMake source directory, generate
`cherry.hpp` as part of the build:

```cmake
orchard_dot_generate_header(CHERRY_HEADER
  SCHEMA cherry.schema.orchard
  NAMESPACE cherry_model)
add_executable(app main.cpp ${CHERRY_HEADER})
target_include_directories(app PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(app PRIVATE orchard::dot)
```

In `main.cpp`, include `"cherry.hpp"` and use `load_model` in place of
`load`. Error and warning handling stay the same; read fields through
`model` instead of `contents`:

```cpp
auto result = load_model<cherry_model::cherry>(sources, "cherry.orchard");
if (!result) {
  std::cerr << render_all(result.error(), sources);
  return 1;
}
std::cout << result->model.version << '\n';
```

For a one-off header, run
`dotorchard gen cherry.schema.orchard --namespace cherry_model -o cherry.hpp`.

For your own structs, provide a `from_value(tag<T>, const value&)` overload.
See [`table_reader`](include/orchard/dot/model/convert.hpp) for an example and
`load_model_all<T>()` for collecting multiple conversion errors.

## Format and schema reference

- Write assignments as `key = value;`. `key { ... }` is shorthand for
  `key = { ... };`. Keys match `[A-Za-z_][A-Za-z0-9_]*` and must be unique
  within a table. `#` starts a line comment.
- Values are strings, signed 64-bit integers, floats, booleans, lists, and
  tables. Strings may use single or double quotes and the escapes
  `\n`, `\t`, `\r`, `\0`, `\\`, `\"`, and `\'`. Lists allow a trailing comma.
- A schema declares fields flat at the top level. Use
  `name: type;` for a required field, `name: type?;` for an optional one,
  or put a constraint block after the type. Types are `string`, `int`,
  `float`, `bool`, `list`, `table`, `number` (integer or float), and
  `timestamp` (an RFC 3339 date-time string such as
  `"2026-01-02T03:04:05Z"`; non-strings fail with `type_mismatch`, bad
  shapes with `invalid_timestamp`).
- Declare nested fields inside the table's constraint block. A list of
  tables uses `of = "table";` with the item fields in the same block.
- Share declarations with `@import`: mark reusable top-level fields `pub`
  (everything else is private), then `@import "other.schema.orchard";` for
  all of them or `@import { a, b } from "other.schema.orchard";` for a
  selection. Imports resolve relative to the importing file, are
  transitive, and report cycles with `import_cycle`; collisions are errors.

| Constraint | Meaning |
| --- | --- |
| `default` | Supply a value when the field is absent. |
| `min`, `max` | Set inclusive numeric bounds. |
| `min_length`, `max_length` | Limit string length in bytes. |
| `min_items`, `max_items` | Limit the number of list items. |
| `of`, `unique` | Set the list item type or reject duplicates with `unique = true`. |
| `one_of` | Restrict a scalar to a list of allowed values. |
| `allow_unknown` | Set to `true` to accept undeclared keys at the schema root, in a table, or in each item of a list of tables. |

### Schema discovery

| Document directive | Behavior |
| --- | --- |
| None | Load `<stem>.schema.orchard` from the document's directory, or return `missing_schema`. |
| `@schema "path"` | Load the schema at an absolute path or a path relative to the document's directory. Naming the sibling schema produces a `redundant_directive` warning. |
| `@no-schema` | Parse without validation or defaults. |
| `@tag` | Host-defined custom tag such as `@cherry`. The library only parses it; linking is deferred to the caller via a `custom_directive_resolver`. Without a resolver the load fails closed with `unresolved_directive` and never falls back to a sibling schema. |

Custom tags are preserved in `document::directive.tag` (without the `@`),
so a host can match the tag string and choose a schema. The resolver
returns a schema, `std::nullopt` to decline (failing with
`unresolved_directive`), or its own diagnostics to explain the decline:

```cpp
source_map map;
auto doc = load(map, "Cherryfile.orchard",
                [&](std::string_view tag, const file_path&)
                    -> std::expected<std::optional<schema>, diagnostics> {
                  if (tag == "cherry")
                    return std::optional<schema>{cherry_build_schema};
                  return std::unexpected(diagnostics{make_error(
                      diag_code::unknown_key, no_span,
                      "unknown tag '" + std::string(tag) + "'")});
                });
```

Loaded results keep the directive (`loaded_document::directive` /
`loaded_model<T>::directive`) for re-emitting with `write_document()`.

A leading UTF-8 byte-order mark is stripped when a file is loaded, so
BOM-prefixed files parse normally. Schema files never take directives:
a schema file starting with `@...` fails with `directive_in_schema`.

Only whitespace and comments may precede a directive. Documents may have
one directive; schema files can't have any. The in-memory overload
`load(sources, name, text)` requires a directive and resolves `@schema`
paths against the working directory.

To supply a schema yourself, use `load_schema()` and `load_path()`, then
call `apply_defaults()` and `validate()` explicitly. `load_path()` and
`parse_string()` do not validate.

## Design

The lexer and parser retain byte spans into the source text. The validator
uses those spans to point to a bad value or an unknown key without searching
the file again. Tables preserve insertion order for serialization, while
loaded documents provide a sorted view for traversal. The generator is a
separate build-time tool; applications link only the library. A
dependency-free language server (`dotorchard lsp`, in `tools/`) serves
live diagnostics to the VSCode and Neovim clients in `editors/`.

[Compatibility policy](COMPATIBILITY.md) · [Release history](CHANGELOG.md) ·
[MIT license](LICENSE)
