# Compatibility policy

Since 1.0, breaking changes to any of the following require a major release:

- `.orchard` syntax and value types
- Schema keys and validation behavior
- Public headers under `include/orchard/dot/`
- The `orchard-dot` CMake package and `orchard::dot` target
- The `orchard-dot-gen` command-line interface
- The shape of generated structs and their `from_value` / `from_value_all`
  overloads
- Diagnostic codes exposed through `diag_code`

Minor releases may add compatible features such as schema keys, diagnostics,
CLI flags, and generated helpers. Patch releases make compatible fixes.

A deprecated API remains available for at least one minor release after a
compiler warning or changelog notice. Removal requires a major release.

Internal headers, platform-specific implementation details, and internal
tool targets may change in any release.
