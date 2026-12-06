# Compatibility policy

Since 2.0, breaking changes to any of the following require a major release:

- `.orchard` syntax and value types
- Schema keys and validation behavior
- Public headers under `include/orchard/dot/`
- The `orchard-dot` CMake package and `orchard::dot` target
- The `orchard`, `orchard-dot-gen`, and `orchard-dot-lsp` command-line interfaces
- The shape of generated structs and their `from_value` / `from_value_all`
  overloads
- Diagnostic codes exposed through `diag_code`
- Editor support under `editors/` (client behavior for published diagnostics
  and highlighting)

2.0 removed the `@contained` directive and the schema `fields` wrapper; both
fail with dedicated diagnostics explaining the migration. It also removed
the `any` schema type (use a declared shape, or a `string` field parsed
host-side); `any` in a schema now fails with an `unknown type` error.

Minor releases may add compatible features such as schema keys, diagnostics,
CLI flags, and generated helpers. Patch releases make compatible fixes.

A deprecated API remains available for at least one minor release after a
compiler warning or changelog notice. Removal requires a major release.

Internal headers, platform-specific implementation details, and internal
tool targets may change in any release.
