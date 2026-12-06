# Examples

Run from the repository root:

```sh
./build/examples/example examples/cherry.orchard
```

Pass `-` instead of a path to read the document from standard input.

| File | Directive | Where the schema comes from |
| --- | --- | --- |
| [`cherry.orchard`](cherry.orchard) | None | [`cherry.schema.orchard`](cherry.schema.orchard) in the same directory |
| [`vehicle.orchard`](vehicle.orchard) | `@schema` | [`schemas/vehicle.schema.orchard`](schemas/vehicle.schema.orchard) |
| [`notes.orchard`](notes.orchard) | `@no-schema` | None; parsed without validation |
| [`harbor/fleet.orchard`](harbor/fleet.orchard) | `@schema` | [`harbor/schemas/fleet.schema.orchard`](harbor/schemas/fleet.schema.orchard) |
| [`harbor/services/auth.orchard`](harbor/services/auth.orchard) | `@schema` | [`harbor/schemas/service.schema.orchard`](harbor/schemas/service.schema.orchard) |
| [`harbor/services/api.orchard`](harbor/services/api.orchard) | `@schema` | [`harbor/schemas/service.schema.orchard`](harbor/schemas/service.schema.orchard) |

Custom directive tags (e.g. `@cherry`) need a host-supplied
`custom_directive_resolver`; the `example` CLI has none, so loading a
custom-tagged document fails closed with `unresolved_directive` (this
includes `@contained`, which was removed in 2.0.0 and now parses as a
custom tag). The CLI re-emits the directive when printing, so its output
reloads as-is.

## Harbor project

[`harbor/`](harbor/README.md) is a complete multi-file project instead of a
single document: a service platform with shared schemas. It exercises the
features the small examples don't:

- `@import` (selective and full) with `pub` / private visibility, including
  a transitive chain through `common.schema.orchard`
- a shared `@type` alias (`port`) and `@enum` (`region`)
- a `timestamp` field (`deployed_at`)
- open tables (`env`, `alerts`) via `allow_unknown` without nested fields
- defaults filling in (`replicas`, `health.path`, `retries`), `one_of`,
  ranges, `unique`, and nested lists of tables

Validate the whole project (from the repository root):

```sh
./build/examples/example --check examples/harbor/fleet.orchard
./build/examples/example --check examples/harbor/services/auth.orchard
./build/examples/example --check examples/harbor/services/api.orchard
```

Or with the installed CLI (see `orchard validate --help`):

```sh
orchard validate examples/harbor/fleet.orchard
```
