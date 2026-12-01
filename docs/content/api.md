---
title: Public API
sidebar_position: 7
---

# Public API

Include the umbrella header for the normal API:

```cpp
#include <orchard/dot.hpp>
```

Everything lives in `orchard::dot`.

`<orchard/dot.hpp>` pulls in diagnostics, source files, load, model, schema,
pipeline, writer, and version. It does not include the low-level lexer or parser
headers; include those explicitly when needed.

## Entrypoints

| API | Purpose |
| --- | --- |
| `parse_string(map, name, text)` | Parse a document from a string |
| `load_path(map, path)` | Parse a `.orchard` file |
| `load_verified(map, doc, schema)` | Parse + defaults + validate |
| `write(value, options)` | Serialize a table document |
| `load_schema(map, path)` | Load and validate a schema file |
| `parse_schema(map, name, text)` | Load a schema from a string |
| `apply_defaults(doc, schema)` | Insert schema defaults |
| `validate(doc, schema)` | Return all validation diagnostics |
| `load_as<T>(map, path)` | Parse and convert without a schema |
| `parse_as<T>(map, name, text)` | Parse a string and convert |
| `load_model<T>(...)` | Verified load + `from_value<T>` |
| `load_model_all<T>(...)` | Verified load + `from_value_all<T>` |

## Error model

Parser failures use:

```cpp
std::expected<T, diagnostic>
```

Schema and validation failures use:

```cpp
std::expected<T, diagnostics>
```

`diagnostics` is `std::vector<diagnostic>`.

```cpp
source_map map;
auto doc = load_path(map, "config.orchard");
if (!doc) {
  std::cerr << render(doc.error(), map);
  return 1;
}
```

Use `render_all` for a diagnostic vector:

```cpp
std::cerr << render_all(errors, map);
```

## Source maps

`source_map` owns source text. `source_span`, diagnostics, and parsed values refer
to byte offsets, so the map must outlive them. Load the schema and document into
the same map when both may produce diagnostics.

```cpp
source_map map;
auto doc = load_verified(map, "config.orchard", "config.schema.orchard");
if (!doc)
  std::cerr << render_all(doc.error(), map);
```

## Version

```cpp
#include <orchard/dot/version.hpp>

orchard::dot::version_string; // "1.0.0"
```

Macros `ORCHARD_DOT_VERSION_MAJOR`, `ORCHARD_DOT_VERSION_MINOR`, and
`ORCHARD_DOT_VERSION_PATCH` are also available.

## CMake

```cmake
add_subdirectory(dotorchard)
target_link_libraries(my_target PRIVATE orchard::dot)
```

Or from an installed package:

```cmake
find_package(orchard-dot CONFIG REQUIRED)
target_link_libraries(my_target PRIVATE orchard::dot)
```
