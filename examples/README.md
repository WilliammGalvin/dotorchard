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

Custom directive tags (e.g. `@cherry`) need a host-supplied
`custom_directive_resolver`; the `example` CLI has none, so loading a
custom-tagged document fails closed with `unresolved_directive` (this
includes `@contained`, which was removed in 2.0.0 and now parses as a
custom tag). The CLI re-emits the directive when printing, so its output
reloads as-is.
