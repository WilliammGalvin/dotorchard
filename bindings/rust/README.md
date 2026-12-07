# dotorchard (Rust)

A pure-Rust port of the [dot.orchard](../..) configuration format: parsing,
validating, and writing `.orchard` files. Dependency-free — the crate uses
only the Rust standard library, matching the dependency-free ethos of the
C++ library. Requires Rust 1.70+ (edition 2021, no Cargo dependencies).

## Install

From crates.io (once published):

```toml
[dependencies]
dotorchard = "1.0"
```

Or depend on a local checkout:

```toml
[dependencies]
dotorchard = { path = "../bindings/rust" }
```

Build and test (no network needed beyond the toolchain itself):

```sh
cargo build
cargo test
cargo clippy -- -D warnings
cargo fmt --check
```

## Quick start

Cherry example, mirroring the root README. Put
`cherry.schema.orchard` next to `cherry.orchard` and the loader finds the
schema by filename:

```rust
use dotorchard::{SourceMap, load, render_all};
use std::path::Path;

let mut map = SourceMap::new();
match load(&mut map, Path::new("examples/cherry.orchard")) {
    Ok(doc) => {
        let name = doc.contents.get("name").unwrap();
        println!("name = {}", name.as_string().unwrap());
    }
    Err(errors) => eprintln!("{}", render_all(&errors, &map)),
}
```

The loader requires a schema unless the document opts out with
`@no-schema`, fills in defaults, and reports every validation error
together with source locations.

## Schema example

```text
# cherry.schema.orchard
version: int;
opt_level: int? { min = 0; max = 3; default = 2; }
```

```rust
use dotorchard::{SourceMap, load_string, render_all};

let mut map = SourceMap::new();
let schema_src = "version: int;\nopt_level: int? { min = 0; max = 3; default = 2; }\n";
let schema = dotorchard::parse_schema(&mut map, "cherry.schema.orchard", schema_src.to_string())
    .unwrap_or_else(|e| panic!("{}", render_all(&e, &map)));

// A document missing `opt_level` loads with the default filled in.
let mut doc = load_string(&mut map, "cherry.orchard", "@no-schema\nversion = 1;\n").unwrap();
dotorchard::apply_defaults(doc.contents.root_mut(), &schema);
assert_eq!(doc.contents.get("opt_level").unwrap().as_int(), Some(2));
```

## Typed models

`FromValue` converts a `Value` into Rust types: `bool`, `String`, all
signed ints plus `u8`/`u16`/`u32`, `f32`/`f64` (ints promote), `Vec<T>`,
`Option<T>`, `BTreeMap<String, T>`, and `Value` itself. Structs implement
the trait with `TableReader`, mirroring the C++ `table_reader` pattern:

```rust
use dotorchard::{Diagnostic, FromValue, TableReader, Value};

#[derive(Default)]
struct Target {
    cpu: String,
    flags: Vec<String>,
}

impl FromValue for Target {
    fn from_value(v: &Value) -> Result<Self, Diagnostic> {
        let mut reader = TableReader::new(v);
        let mut out = Self::default();
        reader.required("cpu", &mut out.cpu);
        reader.optional("flags", &mut out.flags);
        reader.finish(out)
    }
    fn from_value_all(v: &Value) -> Result<Self, Vec<Diagnostic>> {
        let mut reader = TableReader::new(v);
        let mut out = Self::default();
        reader.required("cpu", &mut out.cpu);
        reader.optional("flags", &mut out.flags);
        reader.finish_all(out)
    }
}
```

`ToValue` and `TableBuilder` convert back for writing. `load_model` (and
its seven siblings: `_with_resolver`, `_string`, `_string_with_resolver`,
plus the `_all` aggregating forms of each) verify and convert in one step,
returning `LoadedModel<T> { model, warnings, directive }`.

## Code generation

`generate_rust` emits dependency-free Rust source for a schema — one `pub
struct` per table with `FromValue` implementations — the counterpart of
the C++ `dotorchard gen` header generator:

```rust
use dotorchard::{CodegenOptions, SourceMap, default_root_name, generate_rust};

let mut map = SourceMap::new();
let schema = dotorchard::parse_schema(
    &mut map,
    "cherry.schema.orchard",
    "version: int;\nopt_level: int?;\n".to_string(),
)
.unwrap();
let opts = CodegenOptions::new(default_root_name("cherry"));
let src = generate_rust(&schema, &opts);
// `src` declares `pub struct Cherry` with `Option<i64>` for `opt_level`
// and compiles against this crate only (`use dotorchard::{...};`).
```

Supported types: `string`, `int`, `float`, `number` (int or float),
`bool`, `list`, `table`, and `timestamp` (an RFC 3339 date-time string).
Fields declare constraints in a block: `default`, `min`/`max`,
`min_length`/`max_length` (bytes), `min_items`/`max_items`, `of`/`unique`,
`one_of`, nested `fields`, and `allow_unknown`. Reuse declarations with
`pub @type NAME BASE [constraints]` aliases and `pub @enum NAME { ... }`
string enums; compose schemas with `@import "other.schema.orchard";` or
`@import { a, b } from "other.schema.orchard";`.

## Error rendering example

```text
cherry.orchard:1:11: error: 'version': expected int, found float [type_mismatch]
 1 | version = 1.0;
   |           ^^^
```

```rust
use dotorchard::{SourceMap, parse_schema, parse_string, render_all, validate};

let mut map = SourceMap::new();
let schema =
    parse_schema(&mut map, "cherry.schema.orchard", "version: int;\n".to_string()).unwrap();
let doc = parse_string(&mut map, "cherry.orchard", "version = 1.0;\n".to_string())
    .unwrap()
    .root;
let errors = validate(&doc, &schema);
assert!(!errors.is_empty());
// `render_all` prints every error with its `file:line:col`, `[code]`,
// and source snippet.
eprintln!("{}", render_all(&errors, &map));
```

## API map

| Task | Function |
| --- | --- |
| Load with schema resolution | `load` / `load_string` (plus `_with_resolver` for `@tag`) |
| Raw parse, no validation | `parse_string` / `load_path` / `parse_source` |
| Schema from text / file | `parse_schema` / `load_schema` |
| Apply defaults, validate | `apply_defaults` / `validate` |
| Typed conversion | `FromValue` (`from_value` / `from_value_all`), `TableReader`, `mismatch_error` |
| Convert back for writing | `ToValue`, `TableBuilder` |
| Typed loading (8 variants) | `load_model*` / `load_model_all*` → `LoadedModel<T>` |
| Code generation | `generate_rust` / `CodegenOptions` / `default_root_name` |
| Serialize | `write` / `write_document` |
| Diagnostics | `render` / `render_all` / `has_errors` |

Key types: `SourceMap` (owns all text; must outlive values/diagnostics),
`Value` / `Table` (insertion-ordered), `Contents` (sorted-key view),
`Schema` / `FieldSchema`, `LoadedDocument { contents, warnings, directive }`,
`LoadedModel<T> { model, warnings, directive }`,
`TableReader` / `TableBuilder`, `FromValue` / `ToValue`,
`Diagnostic { severity, code, span, message, notes }`, `DiagCode`
(`type_mismatch`, `unknown_key`, `invalid_timestamp`, `import_cycle`, …),
`SchemaDirective` (`None` / `SchemaPath` / `NoSchema` / `Custom`),
`CodegenOptions` (`root_name`, optional `module_name`).

## Feature parity and intentional divergences

Parity with the C++ core: lexer and parser with byte spans, values
(`string`/`int` i64/`float`/`bool`/`list`/insertion-ordered `table` plus a
sorted view), flat schema declarations with constraint blocks, nested
tables, lists of tables, `@import` (pub/private, selective, relative,
transitive, `import_cycle` + collision errors), directives (none → sibling
or `missing_schema`; `@schema` absolute/relative + `redundant_directive`
warning; `@no-schema`; `@tag` preserved, fail-closed `unresolved_directive`
without a resolver), BOM stripping, directive placement rules,
`load`/`validate`/`apply_defaults` pipeline, typed `load_model`/`load_model_all`
conversion in one step, `generate_rust` struct + `FromValue`
generation (the counterpart of `dotorchard gen`),
`write`/`write_document` round-trip, and `file:line:col` + `[code]` +
snippet rendering.

Intentional divergences (idiomatic Rust):

- Errors are `Result<T, Diagnostic>` for single failures and
  `Result<T, Vec<Diagnostic>>` for pipelines, instead of
  `std::expected`.
- `Value` is an enum (not a variant class); equality ignores spans, as in
  C++.
- `Table::set` overwrites while `insert` rejects duplicates, mirroring the
  C++ `set`/`insert` split.
- The custom-directive resolver is `&dyn Fn(&str, &Path) -> Result<Option<Schema>, Vec<Diagnostic>>`
  rather than `std::function`.
- Typed conversion uses the `FromValue` / `ToValue` traits instead of the
  C++ `from_value<T>` / `to_value()` free functions plus `tag<T>`
  dispatch; `TableReader` / `TableBuilder` / `LoadedModel` keep their C++
  names.
- The two C++ `table_reader::optional()` overloads are `optional` (plain
  destination, absent keeps its default) and `optional_opt` (`Option<T>`
  destination, absent resets to `None`), since Rust cannot overload by
  argument type.
- There is no `ToValue` or `FromValue` implementation for
  `u64`/`u128`/`usize`: those may exceed the document `i64`, so callers
  cast explicitly — mirroring the C++ `static_assert` on `to_value`.
- `default_root_name` returns `PascalCase` (`"my-app"` → `"MyApp"`); the
  C++ version sanitizes to the file-stem spelling. Generated code has
  `use dotorchard::{...};` and compiles against this crate only; there is
  no `dotorchard gen` CLI counterpart in this crate (call `generate_rust`
  instead).
- Float formatting uses Rust's shortest round-trip form (`1e300`), while
  the C++ writer emits `std::to_chars` form (`1e+300`). Both parse back to
  the same value in either implementation.
- `parse` (token level, and therefore `parse_string`/`load_path`) accepts
  and drops a leading directive exactly like the C++ implementation does,
  even though the C++ header comment says directives are rejected there.
  Use `parse_document` when the directive matters.
- String loads via `load_string` strip no BOM and resolve `@schema`
  against the working directory, matching the C++ `load` string overload.
