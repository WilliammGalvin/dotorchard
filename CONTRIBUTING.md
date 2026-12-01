# Contributing

## Build and test

```sh
cmake -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The library is C++23 and is tested with GCC/libstdc++, Clang/libc++, and MSVC.

## Compatibility

`dot.orchard` is at 1.0. Changes to the `.orchard` syntax, schema keys and
semantics, public C++ API, diagnostic codes, or generated-code shape are
compatibility changes. Read `COMPATIBILITY.md` before making them.

## Branches

- `main` is release-ready.
- `develop` is the integration branch for the next release.
- Use focused feature/fix commits on `develop`; release tags are created from
  `main` after review.
