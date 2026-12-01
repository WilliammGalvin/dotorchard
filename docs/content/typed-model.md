---
title: Typed models
sidebar_position: 4
---

# Typed models

Parsing always produces the generic `value` model. Typed C++ structs are an
optional conversion layer.

## Define a converter

```cpp
#include <orchard/dot.hpp>

using namespace orchard::dot;

struct target_cfg {
  std::string cpu;
  std::vector<std::string> flags;
};

convert_result<target_cfg> from_value(tag<target_cfg>, const value &v) {
  table_reader reader(v);
  target_cfg cfg;
  reader.required("cpu", cfg.cpu)
        .optional("flags", cfg.flags);
  return reader.finish(std::move(cfg));
}
```

`table_reader` provides:

- `required(key, member)` — error when missing
- `optional(key, member)` — skip when missing
- `allow_unknown()` — permit undeclared keys
- `finish(obj)` — return the first conversion error
- `finish_all(obj)` — return every conversion error as `diagnostics`

## Unchecked loading

```cpp
source_map map;
auto cfg = load_as<target_cfg>(map, "target.orchard");
if (!cfg) {
  std::cerr << render(cfg.error(), map);
  return 1;
}
```

`load_as<T>` parses and converts without a schema.

## Verified loading

```cpp
source_map map;
auto cfg = load_model<target_cfg>(
    map, "target.orchard", "target.schema.orchard");
if (!cfg) {
  std::cerr << render_all(cfg.error(), map);
  return 1;
}
```

`load_model<T>` runs the full pipeline:

1. parse schema
2. parse document
3. apply defaults
4. validate
5. call `from_value<T>`

## Aggregated errors

Use `finish_all` in the converter:

```cpp
convert_result_all<target_cfg>
from_value_all(tag<target_cfg>, const value &v) {
  table_reader reader(v);
  target_cfg cfg;
  reader.required("cpu", cfg.cpu)
        .optional("flags", cfg.flags);
  return reader.finish_all(std::move(cfg));
}
```

Then use `load_model_all<T>`:

```cpp
auto cfg = load_model_all<target_cfg>(
    map, "target.orchard", "target.schema.orchard");
if (!cfg) {
  std::cerr << render_all(cfg.error(), map);
  return 1;
}
```

If no `from_value_all<T>` overload exists, the default implementation wraps the
single error from `from_value<T>`.

## Generated converters

`orchard-dot-gen` writes both `from_value` and `from_value_all` overloads, so
generated models work with either loader. See [Code generation](./codegen.md).
