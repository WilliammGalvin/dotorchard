# dot.orchard

[![CI](https://github.com/WilliammGalvin/dotorchard/actions/workflows/ci.yml/badge.svg)](https://github.com/WilliammGalvin/dotorchard/actions/workflows/ci.yml)

`dot.orchard` is a strict, schema-first data format: a document is only valid
if a schema declares everything in it. TOML and JSON accept anything
well-formed; orchard rejects anything undeclared. Unknown keys are errors
unless the schema opts in with `allow_unknown`, `int` and `float` are distinct
types, and documents are never silently left unvalidated — loading fails
closed when no schema can be resolved. Files use the `.orchard` extension.

`.orchard` files are the format behind the manifest and configuration
files in many of my upcoming portfolio projects, including the orchard build system
and the petal library.

This is the `1.0` release: the file format, schema language, public C++ API, and
generated-code contract are covered by [COMPATIBILITY.md](COMPATIBILITY.md).

## Overview

This project is a C++23 library for verifying `.orchard` files against a
schema first, and for creating, parsing, and writing them second.
Validation is the default path, not an afterthought: the verified pipeline
loads the schema, parses the document, applies defaults, and rejects the
document when anything is missing, undeclared, mistyped, or out of range.

The `orchard_dot` and `orchard_codegen` libraries are hand-rolled, with no
third-party dependencies, as are the `example` and `orchard-dot-gen` CLIs.
There are
a few central pieces of this project:

**Lexer**
Turns the raw document text into a stream of tokens.

**Parser**
Builds an in-memory document (tree of values) from those tokens.

**Writer**
Serializes a document back out as an `.orchard` file.

**Verifier**
Checks that a document has the structure it is supposed
to have, using a schema written as an `.orchard` file, and can apply
schema defaults before converting the document into a typed model.

## Format

Orchard files are made of key-value pairs:

```JSON
# project config
name = "cherry";
version = 1;
opt_level = 2;
pure = true;
ratio = 0.75;
features = ["foo", "bar"];

target {
  cpu = "amd";
  flags = ["-O2", "-fno-exceptions"];
}

deps {
  petal = {
    path = "../petal";
  };
}
```

### Rules

- A pair is a `key = value;`. The semicolon is required,
the grammar doesn't require any specified indentation or new lines.
- `key { ... }` opens a section. It is a shorthand for `key = { ... };`,
with no `=` and no trailing `;`;
- Keys are identifiers: letters, digits and `_`, not starting with a digit.
- Duplicate keys are an error. Key order is **preserved**.
- `#` starts a comment that runs until the end of the line.

### Types

**Primitive Types**:

- **String**: `"cherry"`, `"say \"hi\"\n"`
- **Integer**: `42`, `-7`, `+3`
- **Float**: `0.75`, `-2.5e3`
- **Boolean**: `true`, `false`
- **List**: `[1, 2, 3]`, `[]`
- **Table**: `{ a = 1; }`

**Notes**:

- `1` and `1.0` are different types
- Integers are 64-bit signed
- Lists may have a trailing comma
- Strings support escape characters

## Library Usage

### Load a document

```cpp
#include <orchard/dot.hpp>

using namespace orchard::dot;

source_map map;
auto doc = load(map, "cherry.orchard");
if (!doc) {
  std::cerr << render_all(doc.error(), map);
  return 1;
}

const auto* name = doc->contents.get("name");
if (name)
  std::cout << *name->as_string() << '\n';

// Sorted access: iteration and operator[] visit keys in byte order.
for (const auto& field : doc->contents)
  std::cout << field.key << '\n';

// Non-fatal warnings (e.g. a redundant directive) ride along on success:
if (!doc->warnings.empty())
  std::cerr << render_all(doc->warnings, map);
```

`load()` is the only document pipeline. The schema comes from the
document's directive or its sibling `<stem>.schema.orchard` (see
Schema resolution below): defaults are applied and the document is
validated, or loading fails. There is no separate explicit-schema call.
A string overload `load(map, name, text)` works the same for in-memory
text.

### Load into your own structs

```cpp
#include <orchard/dot.hpp>

using namespace orchard::dot;

...

struct target_cfg {
  std::string cpu;
  std::vector<std::string> flags;
};

convert_result<target_cfg> from_value(tag<target_cfg>, const value &v) {
  table_reader reader(v);
  target_cfg cfg;
  reader.required("cpu", cfg.cpu).optional("flags", cfg.flags);
  
  return reader.finish(std::move(cfg));
}

auto cfg = load_model<target_cfg>(map, "target.orchard");
```

`load_model<T>` validates first (via the document's directive/sibling),
then converts with your `from_value<T>` overload. `load_model_all<T>`
does the same but aggregates every conversion error. String overloads
`load_model<T>(map, name, text)` and `load_model_all<T>(map, name, text)`
take in-memory text instead of a file. All three return `loaded_document`
/ `loaded_model<T>` structs carrying the result plus a `warnings` vector;
warnings (such as `redundant_directive`, emitted when `@schema` names the
sibling the loader would find anyway) never fail the load — check
`has_errors()` to distinguish them from errors.

### Write a document

```cpp
#include <orchard/dot.hpp>

using namespace orchard::dot;

...

value cfg = table{}
  .set("name", "cherry")
  .set("features", value_list{"bar", "foo"});

auto text = write(cfg);
```

### Validate with a schema

Schemas are ordinary `.orchard` files rooted at a `fields` table. Each field
declares its type after a colon; a trailing `?` marks the field optional
(bare fields are required):

```JSON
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

Fields are written `name: type` (or `name: type?` when optional), optionally
followed by a `{ ... }` block of constraint keys: `default`, `min`, `max`,
`min_length`, `max_length`, `min_items`, `max_items`, `unique`, `of`,
`one_of`, and `allow_unknown`. Supported types are `string`, `int`,
`float`, `number`, `bool`, `list`, `table`, and `any`. `number` accepts either an
integer or a float; `any` accepts every value type. Unknown document keys are
errors unless the containing schema/table sets `allow_unknown = true`.

String fields support `min_length` / `max_length`. List fields support
`min_items` / `max_items` and `unique`. String lengths are byte counts.

Lists of tables use `of = "table"` with nested fields declared directly:

```orchard
fields {
  dependencies: list {
    of = "table";

    name: string;
    version: string?;
  }
}
```

The one-way file-to-model pipeline resolves the schema from the document,
applies defaults, validates, and returns the verified document:

```cpp
#include <orchard/dot.hpp>

using namespace orchard::dot;

source_map map;
auto doc = load(map, "cherry.orchard");
if (!doc) {
  std::cerr << render_all(doc.error(), map);
  return 1;
}
```

Use `load_model<T>` to validate and convert in one step using your existing
`from_value<T>` overload:

```cpp
auto cfg = load_model<target_cfg>(map, "target.orchard");
if (!cfg) {
  std::cerr << render_all(cfg.error(), map);
  return 1;
}
```

Inside a `table_reader`-based `from_value<T>`, use `finish_all()` instead of
`finish()` to return every conversion error:

```cpp
auto result = reader.finish_all(std::move(cfg));
if (!result)
  std::cerr << render_all(result.error(), map);
```

Use `load_model_all<T>` when the whole pipeline should report all conversion
errors:

```cpp
auto cfg = load_model_all<target_cfg>(map, "target.orchard");
```

The lower-level steps are also public (manual schema + document handling):

```cpp
auto schema = load_schema(map, "cherry.schema.orchard");
if (!schema) {
  std::cerr << render_all(schema.error(), map);
  return 1;
}

auto doc = load_path(map, "cherry.orchard");
if (!doc) {
  std::cerr << render(doc.error(), map);
  return 1;
}

apply_defaults(*doc, *schema);
auto errors = validate(*doc, *schema);
if (has_errors(errors)) {
  std::cerr << render_all(errors, map);
  return 1;
}
```

### Schema resolution

Documents declare which schema validates them with a top-of-file directive.
Only whitespace and `#` comments may precede the directive. At most one
directive is allowed per file: duplicates, combinations, and directives
anywhere else are errors. Schema files themselves never take directives;
directives are document-only.

| Directive | Meaning |
| --- | --- |
| `@schema "relative/path"` | Validate against the schema at the given path, resolved relative to the document file's directory (the current working directory for string/stdin loads). |
| `@no-schema` | Explicit opt-out: parse only, with no validation. |
| `@contained` | The file carries its own rules in a top-level `schema { fields { ... } }` table written in the normal 1.0 declaration syntax (`name: type`, `name: type?`); the block must be present or loading fails. Embedded defaults are applied like a separate schema file. |
| `@tag` | Host-defined tag such as `@cherry`. The library only parses it; linking is deferred to the caller. |

```orchard
@schema "cherry.schema.orchard"

name = "cherry";
```

Custom tags are preserved in `document::directive.tag` (without the `@`),
so a host can compare the tag with a string and choose a schema. The
convenience overload of `load()` takes a `custom_directive_resolver`:

```cpp
source_map map;
auto doc = load(map, "Cherryfile.orchard",
                [&](std::string_view tag, const file_path&) {
                  if (tag == "cherry")
                    return std::optional<schema>{cherry_build_schema};
                  return std::optional<schema>{};
                });
```

Without a resolver, a custom tag fails closed with
`unresolved_directive`; it never falls back to a sibling schema.

When a document has no directive, the loader falls back to a sibling
`<stem>.schema.orchard` next to the document file when one exists. Otherwise
loading fails with a diagnostic: documents are never silently left
unvalidated. (The sibling default is unavailable for string/stdin loads, which
resolve `@schema` paths against the current working directory instead.)

`load(map, doc)` is the single verified entry point and follows the
directive/sibling convention described here.

The example CLI takes a single document path and resolves the schema from the
directive or sibling convention:

```sh
./build/examples/example examples/cherry.orchard
```

Use `--check` to validate without printing the model.

### Generate structs from a schema

Headers are generated at build time — just declare the schema and build.
The `orchard_dot_generate_header` CMake helper runs `orchard-dot-gen`
for you (needs `ORCHARD_DOT_BUILD_TOOLS=ON`, the default):

```cmake
orchard_dot_generate_header(APP_HEADER SCHEMA app.schema.orchard
  NAMESPACE app_model)
add_executable(app main.cpp ${APP_HEADER})
target_include_directories(app PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(app PRIVATE orchard::dot)
```

`SCHEMA` is required; `NAME` defaults to the schema file stem minus a
trailing `.schema`, `OUTPUT` to `<binary-dir>/<NAME>.hpp`, and the call
also creates a `<TARGET>` guarding generation. Installed packages get
the same function via `find_package(orchard-dot)` (it drives the
installed `orchard-dot-gen`).

Invoked directly, the tool takes the schema path positionally. `--name` sets the
root struct name (default: the schema file stem), `--namespace` sets the
generated namespace (default: none), and `-o`/`--output` selects the output
file (default: stdout). `-h`/`--help` prints usage.

Required fields become direct members; optional fields become `std::optional<T>`.
Nested tables and lists of tables become nested generated structs. The generated
`from_value` overloads work directly with `load` and `load_model<T>`:

```cpp
#include "cherry_model.hpp"

source_map map;
auto model = load_model<cherry_model::cherry>(
    map, "examples/cherry.orchard");
if (!model) {
  std::cerr << render_all(model.error(), map);
  return 1;
}
```

## Building project

Requires CMake 3.23+ and a C++23 compiler. From the root directory:

```sh
cmake -B build
cmake --build build
ctest --test-dir build --output-on-failure
./build/examples/example examples/cherry.orchard
```

The `example` and `orchard-dot-gen` CLIs are hand-rolled like the libraries
and build everywhere with no third-party dependencies.

The example CLI takes a single document path; the schema comes from the
document's directive or the sibling `<stem>.schema.orchard` convention (see
above). On success it
prints the verified model; on failure it prints all parse, schema, and validation
diagnostics with source snippets and exits nonzero. Use `--check` to validate
without printing the model. Both CLIs accept `-h`/`--help`:

```sh
./build/examples/example --check examples/cherry.orchard
```

To use it from another CMake project:

```cmake
add_subdirectory(dotorchard)
target_link_libraries(my_target PRIVATE orchard::dot)
```

## License

Distributed under the MIT License. See [LICENSE](LICENSE) for details.
