# Compatibility policy

`dot.orchard` 1.0 establishes a stable contract for the file format, schema
language, public C++ API, and generated code.

## Versioning

The project follows semantic versioning:

- **Major** — breaking changes to the file format, schema language, public API,
  diagnostics that users are expected to match, or generated-code shape.
- **Minor** — backward-compatible features.
- **Patch** — backward-compatible fixes.

## Stable surfaces

The following are stable as of 1.0:

- `.orchard` syntax and value types
- schema keys and validation semantics
- public headers under `include/orchard/dot/`
- `orchard::dot` CMake package and target
- `orchard-dot-gen` command-line interface
- generated struct shape and `from_value` / `from_value_all` overloads
- diagnostic codes exposed through `diag_code`

## Additive changes

New schema keys, new diagnostics, new CLI flags, and new generated helper
functions may be added in minor releases. Existing documents, schemas, and
generated headers should continue to compile and behave the same.

## Deprecation

Deprecated APIs remain available for at least one minor release with a compiler
warning or release-note notice. Removal requires the next major release.

## Source compatibility

The library supports C++23 compilers on Linux, macOS, and Windows. Platform
specific implementation details, internal headers, and targets under `tools/`
other than `orchard-dot-gen` are not part of the public compatibility promise.
