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
| Serialize | `write` / `write_document` |
| Diagnostics | `render` / `render_all` / `has_errors` |

Key types: `SourceMap` (owns all text; must outlive values/diagnostics),
`Value` / `Table` (insertion-ordered), `Contents` (sorted-key view),
`Schema` / `FieldSchema`, `LoadedDocument { contents, warnings, directive }`,
`Diagnostic { severity, code, span, message, notes }`, `DiagCode`
(`type_mismatch`, `unknown_key`, `invalid_timestamp`, `import_cycle`, …),
`SchemaDirective` (`None` / `SchemaPath` / `NoSchema` / `Custom`).

## Feature parity and intentional divergences

Parity with the C++ core: lexer and parser with byte spans, values
(`string`/`int` i64/`float`/`bool`/`list`/insertion-ordered `table` plus a
sorted view), flat schema declarations with constraint blocks, nested
tables, lists of tables, `@import` (pub/private, selective, relative,
transitive, `import_cycle` + collision errors), directives (none → sibling
or `missing_schema`; `@schema` absolute/relative + `redundant_directive`
warning; `@no-schema`; `@tag` preserved, fail-closed `unresolved_directive`
without a resolver), BOM stripping, directive placement rules,
`load`/`validate`/`apply_defaults` pipeline, `write`/`write_document`
round-trip, and `file:line:col` + `[code]` + snippet rendering.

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
- There is no typed `load_model<T>` / codegen layer yet; convert from
  `Value` with plain `match` code. The C++ `dotorchard gen` CLI has no
  Rust counterpart in this crate.
- Float formatting uses Rust's shortest round-trip form (`1e300`), while
  the C++ writer emits `std::to_chars` form (`1e+300`). Both parse back to
  the same value in either implementation.
- `parse` (token level, and therefore `parse_string`/`load_path`) accepts
  and drops a leading directive exactly like the C++ implementation does,
  even though the C++ header comment says directives are rejected there.
  Use `parse_document` when the directive matters.
- String loads via `load_string` strip no BOM and resolve `@schema`
  against the working directory, matching the C++ `load` string overload.
