---
title: File format
sidebar_position: 2
---

# File format

`.orchard` files contain a single table at the root. The format is made of
key-value pairs and nested tables.

```orchard
# project config
name = "cherry";
version = 1;
opt_level = 2;
pure = true;
ratio = 0.75;
features = ["simd", "lto"];

target {
  cpu = "znver4";
  flags = ["-O2", "-fno-exceptions"];
}

deps {
  petal = { path = "../petal"; };
}
```

## Rules

- A pair is `key = value;`. The semicolon is required.
- `key { ... }` is shorthand for `key = { ... };`, with no `=` and no trailing `;`.
- Keys are identifiers: letters, digits, and `_`, not starting with a digit.
- Duplicate keys are an error. Key order is preserved.
- `#` starts a comment that runs to the end of the line.
- Whitespace and newlines are insignificant; indentation is not required.

## Types

| Type | Examples |
| --- | --- |
| String | `"cherry"`, `"say \"hi\"\n"` |
| Integer | `42`, `-7`, `+3` |
| Float | `0.75`, `-2.5e3` |
| Boolean | `true`, `false` |
| List | `[1, 2, 3]`, `[]` |
| Table | `{ a = 1; }` |

Notes:

- `1` and `1.0` are different types.
- Integers are signed 64-bit.
- Lists may have a trailing comma.
- Strings support escape sequences.
- Single-quoted strings are accepted by the lexer but normalized to double
  quotes when written.

## Current type limits

Version 1.0 does not include `null`, date/time values, or multiline strings.
Those values should be stored as strings if needed:

```orchard
created_at = "2026-12-01T12:00:00Z";
```

## Root document

The root is always a table. An empty file or a file containing only comments is
a valid empty table.

## Writer behavior

`write()` produces normalized `.orchard` output:

- keys retain insertion order
- comments are not preserved
- nested tables use `key { ... }`
- long lists are wrapped using the configured `max_inline_width`
- floating-point output is finite and platform-independent
