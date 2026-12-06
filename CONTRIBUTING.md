# Contributing

## Building and testing

```sh
cmake -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

CI builds and tests on Linux, macOS, and Windows.

## Compatibility

Check the [compatibility policy](COMPATIBILITY.md) before changing the format,
schema rules, public API, diagnostics, or generated code.

## Branches

Target `develop` with focused feature or fix commits. Releases are tagged
from `main` after review.
