---
title: Introduction
slug: /
sidebar_position: 1
---

# dot.orchard

`dot.orchard` is a human-readable data format and a C++23 library for parsing,
validating, writing, and converting `.orchard` files. It sits in the same space
as TOML and JSON, with a schema language designed for metadata and configuration.

```orchard
name = "cherry";
version = 1;
features = ["simd", "lto"];

target {
  cpu = "znver4";
  flags = ["-O2", "-fno-exceptions"];
}
```

## What the library provides

- A hand-written lexer, parser, and writer with no runtime dependencies.
- An insertion-ordered `value` / `table` model with source spans.
- Rich diagnostics with file, line, column, and source snippets.
- Schema validation, defaults, ranges, enum-like `one_of`, nested tables, and
  lists of tables.
- Typed conversion through `from_value<T>`, `table_reader`, and
  `load_model<T>`.
- Aggregated conversion errors through `finish_all` and `load_model_all<T>`.
- `orchard-dot-gen` for generating C++ structs and converters from a schema.
- A small validation CLI.

## Quick start

```sh
cmake -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/example/example example/cherry.schema.orchard example/cherry.orchard
```

Validate without printing the model:

```sh
./build/example/example --check example/cherry.schema.orchard example/cherry.orchard
```

Generate structs:

```sh
./build/tools/gen/orchard-dot-gen example/cherry.schema.orchard \
  --name cherry \
  --namespace cherry_model \
  --output cherry_model.hpp
```

## Where to go next

- [File format](./format.md)
- [Schema language](./schema.md)
- [Typed models](./typed-model.md)
- [Code generation](./codegen.md)
- [CLI](./cli.md)
- [Public API](./api.md)
- [Compatibility policy](./compatibility.md)
