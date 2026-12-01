---
title: Code generation
sidebar_position: 5
---

# Code generation

`orchard-dot-gen` generates C++ structs and `from_value` / `from_value_all`
overloads from a schema.

## Command

```sh
orchard-dot-gen <schema.orchard> [options]
```

| Option | Meaning |
| --- | --- |
| `--name <root>` | Root struct name. Defaults to the schema file stem |
| `--namespace <ns>` | Generated namespace, using `::` for nesting |
| `-o`, `--output <file>` | Write the header to a file. Default: stdout |
| `-h`, `--help` | Show usage |

Example:

```sh
./build/tools/gen/orchard-dot-gen example/cherry.schema.orchard \
  --name cherry \
  --namespace cherry_model \
  --output cherry_model.hpp
```

## Generated shape

Given:

```orchard
fields {
  name {
    type = "string";
    required = true;
  }

  target {
    type = "table";
    fields {
      cpu {
        type = "string";
        required = true;
      }
      flags {
        type = "list";
        of = "string";
      }
    }
  }
}
```

the generated header contains approximately:

```cpp
struct project_target {
  std::string cpu{};
  std::optional<std::vector<std::string>> flags{};
};

struct project {
  std::string name{};
  std::optional<project_target> target{};
};
```

Every generated struct also receives:

- `from_value(tag<T>, const value&)`
- `from_value_all(tag<T>, const value&)`

The overloads are placed in the generated namespace, so ADL makes
`load_model<T>` and `load_model_all<T>` work.

## Type mapping

| Schema field | Generated member |
| --- | --- |
| `string` | `std::string` |
| `int` | `std::int64_t` |
| `float` | `double` |
| `number` | `double` |
| `bool` | `bool` |
| `any` | `::orchard::dot::value` |
| `list` with no `of` | `std::vector<::orchard::dot::value>` |
| list of scalar | `std::vector<T>` |
| list of table | `std::vector<GeneratedStruct>` |
| list of list | `std::vector<std::vector<::orchard::dot::value>>` |
| table | generated nested struct |

Fields without `required = true` become `std::optional<T>`.

## Names

- Struct names are `<root>_<field>_<field>`.
- C++ keywords are suffixed with `_`.
- Colliding member and child-struct names receive numeric suffixes.
- Invalid characters are replaced with `_`.

## Defaults

Schema defaults are applied by `load_verified` / `load_model`, before typed
conversion. Generated structs do not currently embed schema defaults as member
initializers.

## Current codegen limits

- `one_of` fields are generated as their base type, not as C++ enums.
- There is no custom type-mapping or field-name annotation support.
- Generated headers are a snapshot; regenerate after schema changes.
- The generated header is not currently wired into CMake automatically.
