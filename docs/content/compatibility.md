---
title: Compatibility policy
sidebar_position: 9
---

# Compatibility policy

`dot.orchard` 1.0 establishes a stable contract for the file format, schema
language, public C++ API, and generated code.

## Versioning

The project follows semantic versioning:

- **Major** — breaking changes to format, schema language, public API,
  diagnostics that users are expected to match, or generated-code shape.
- **Minor** — backward-compatible features.
- **Patch** — backward-compatible fixes.

## Stable surfaces

- `.orchard` syntax and value types
- schema keys and validation semantics
- public headers under `include/orchard/dot/`
- `orchard::dot` CMake package and target
- `orchard-dot-gen` CLI
- generated struct shape and `from_value` / `from_value_all` overloads
- diagnostic codes exposed through `diag_code`

## Additive changes

New schema keys, diagnostics, CLI flags, and generated helpers may be added in
minor releases. Existing documents, schemas, and generated headers should
continue to compile and behave the same.

## Deprecation

Deprecated APIs remain for at least one minor release with a warning or release
note. Removal requires the next major release.

## Source compatibility

The library targets C++23 compilers on Linux, macOS, and Windows. Internal
headers, implementation details, and non-public CMake targets are not part of
the compatibility promise.
