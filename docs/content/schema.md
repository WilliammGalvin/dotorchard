---
title: Schema language
sidebar_position: 3
---

# Schema language

Schemas are ordinary `.orchard` files rooted at a `fields` table. A schema
describes the required shape of a document. Each field declares its type
after a colon; a trailing `?` marks the field optional (bare fields are
required):

```orchard
fields {
  name: string {
    min_length = 1;
  }

  opt_level: int? {
    min = 0;
    max = 3;
    default = 2;
  }

  features: list? {
    of = "string";
    min_items = 1;
    unique = true;
  }

  target: table? {
    cpu: string;
  }
}
```

## Field declarations

A field is `name: type`, optionally `name: type?` when the document may
omit it, optionally followed by a `{ ... }` block of constraint keys.

| Key | Applies to | Meaning |
| --- | --- | --- |
| `default` | all fields | Value inserted when the field is missing |
| `min` / `max` | numeric fields | Inclusive numeric range |
| `min_length` / `max_length` | strings | Byte length range |
| `min_items` / `max_items` | lists | Element-count range |
| `unique` | lists | Items must not be duplicated |
| `of` | lists | Element type |
| `one_of` | scalar fields | Allowed values |
| `allow_unknown` | tables and lists of tables | Permit undeclared keys |

Table and list-of-table fields declare their nested fields directly inside
their block.

## Types

| Schema type | Accepted document values | Generated C++ type |
| --- | --- | --- |
| `string` | strings | `std::string` |
| `int` | integers | `std::int64_t` |
| `float` | floats | `double` |
| `number` | integers or floats | `double` |
| `bool` | booleans | `bool` |
| `list` | lists | `std::vector<T>` |
| `table` | tables | generated struct |
| `any` | any value | `::orchard::dot::value` |

## Nested tables

Declare nested fields directly inside the table block:

```orchard
fields {
  target: table {
    cpu: string;
  }
}
```

## Lists of tables

Use `of = "table"` together with nested fields declared directly:

```orchard
fields {
  dependencies: list {
    of = "table";

    name: string;
    version: string?;
  }
}
```

Each element is validated independently. Errors use indexed paths such as
`dependencies[0].name`.

## Unknown keys

Unknown document keys are errors by default. Allow them at the schema root:

```orchard
allow_unknown = true;

fields {
  name: string?;
}
```

Or on a specific table:

```orchard
fields {
  metadata: table? {
    allow_unknown = true;

    owner: string?;
  }
}
```

## Defaults

Defaults are applied before validation. A field with a default satisfies
its requiredness even when the document omits it.

```orchard
fields {
  opt_level: int? {
    default = 2;
  }
}
```

## Validation order

The verified pipeline performs:

1. Load and validate the schema definitions.
2. Parse the document.
3. Apply defaults recursively.
4. Validate types, required fields, unknown keys, ranges, and list rules.
5. Return all validation errors.

```cpp
source_map map;
auto doc = load_verified(map, "cherry.orchard", "cherry.schema.orchard");
if (!doc) {
  std::cerr << render_all(doc.error(), map);
  return 1;
}
```

## Error codes

Schema validation uses diagnostics such as:

- `invalid_schema`
- `missing_key`
- `unknown_key`
- `type_mismatch`
- `out_of_range`
- `not_one_of`
- `duplicate_item`
