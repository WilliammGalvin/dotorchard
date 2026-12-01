---
title: Schema language
sidebar_position: 3
---

# Schema language

Schemas are ordinary `.orchard` files rooted at a `fields` table. A schema
describes the required shape of a document.

```orchard
fields {
  name {
    type = "string";
    required = true;
    min_length = 1;
  }

  opt_level {
    type = "int";
    min = 0;
    max = 3;
    default = 2;
  }

  features {
    type = "list";
    of = "string";
    min_items = 1;
    unique = true;
  }

  target {
    type = "table";
    fields {
      cpu {
        type = "string";
        required = true;
      }
    }
  }
}
```

## Field definition keys

| Key | Applies to | Meaning |
| --- | --- | --- |
| `type` | all fields | Required type name |
| `required` | all fields | Missing field is an error |
| `default` | all fields | Value inserted when the field is missing |
| `min` / `max` | numeric fields | Inclusive numeric range |
| `min_length` / `max_length` | strings | Byte length range |
| `min_items` / `max_items` | lists | Element-count range |
| `unique` | lists | Items must not be duplicated |
| `of` | lists | Element type |
| `one_of` | scalar fields | Allowed values |
| `fields` | tables and lists of tables | Nested field schema |
| `allow_unknown` | tables and lists of tables | Permit undeclared keys |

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

Use a nested `fields` table:

```orchard
fields {
  target {
    type = "table";
    fields {
      cpu {
        type = "string";
        required = true;
      }
    }
  }
}
```

## Lists of tables

Use `of = "table"` together with `fields`:

```orchard
fields {
  dependencies {
    type = "list";
    of = "table";
    fields {
      name {
        type = "string";
        required = true;
      }
      version {
        type = "string";
      }
    }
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
  name {
    type = "string";
  }
}
```

Or on a specific table:

```orchard
fields {
  metadata {
    type = "table";
    allow_unknown = true;
    fields {
      owner {
        type = "string";
      }
    }
  }
}
```

## Defaults

Defaults are applied before validation. A field with a default satisfies
`required` even when the document omits it.

```orchard
fields {
  opt_level {
    type = "int";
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
