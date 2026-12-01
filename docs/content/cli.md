---
title: CLI
sidebar_position: 6
---

# CLI

The example executable validates a schema and document through the same library
pipeline.

```sh
./build/example/example <schema.orchard> <document.orchard>
```

Validate without printing the resulting model:

```sh
./build/example/example --check <schema.orchard> <document.orchard>
```

## Success

```sh
./build/example/example example/cherry.schema.orchard example/cherry.orchard
```

prints the normalized verified document.

## Failure

```sh
./build/example/example example/cherry.schema.orchard bad.orchard
```

prints every parse, schema, and validation diagnostic with a source snippet, then
exits with status `1`.

```text
bad.orchard:1:8: error: 'name': expected string, found integer [type_mismatch]
 1 | name = 1;
   |        ^
```

## Exit codes

| Code | Meaning |
| --- | --- |
| `0` | Success |
| `1` | Parse, schema, validation, or write error |
| `2` | Bad command-line usage |

The CLI is intentionally small. The library API is the primary interface for
embedding validation or model loading in other tools.
