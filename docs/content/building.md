---
title: Building and testing
sidebar_position: 8
---

# Building and testing

## Requirements

- CMake 3.23+
- A C++23 compiler

## Library and example

```sh
cmake -B build
cmake --build build
./build/example/example example/cherry.schema.orchard example/cherry.orchard
```

## Tests

```sh
ctest --test-dir build --output-on-failure
```

Tests cover the base layer, model/conversion layer, schemas, syntax, pipeline,
CLI, code generation, and generated-code compilation.

## CMake options

| Option | Default | Meaning |
| --- | --- | --- |
| `ORCHARD_DOT_BUILD_TESTS` | top-level ON | Build tests |
| `ORCHARD_DOT_BUILD_EXAMPLES` | top-level ON | Build example CLI |
| `ORCHARD_DOT_BUILD_TOOLS` | top-level ON | Build `orchard-dot-gen` |
| `ORCHARD_DOT_INSTALL` | top-level ON | Generate install rules |

## Install

```sh
cmake --install build --prefix /path/to/install
```

This installs:

- headers under `include/orchard`
- the static library
- the CMake package `orchard-dot`
- the `orchard-dot-gen` executable

## Documentation site

The Docusaurus site lives in `docs/`:

```sh
cd docs
npm install
npm run start
npm run build
```

## CI

GitHub Actions builds and tests on Ubuntu, Windows, and macOS 15, runs
ASan/UBSan on Linux, verifies the installed package with an external consumer,
and builds the documentation site.
