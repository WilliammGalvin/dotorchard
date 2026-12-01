---
title: Contributing
sidebar_position: 11
---

# Contributing

## Build and test

```sh
cmake -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The library is tested with GCC/libstdc++, Clang/libc++, and MSVC.

## Compatibility

`dot.orchard` is at 1.0. Changes to the `.orchard` syntax, schema keys and
semantics, public C++ API, diagnostic codes, or generated-code shape are
compatibility changes. Read the [compatibility policy](./compatibility.md) before
making them.

## Branches

- `main` is release-ready.
- `develop` is the integration branch for the next release.
- Feature and fix commits go on `develop`; release tags are created from `main`
  after review.
