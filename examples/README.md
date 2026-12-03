# Examples

Each `.orchard` file below demonstrates one schema-inclusion mode. Run any of
them through the single-path CLI:

```sh
./build/examples/example examples/<file>.orchard
```

| File | Mode | Schema source |
| --- | --- | --- |
| `cherry.orchard` | sibling default | `cherry.schema.orchard` next to the document (no directive) |
| `vehicle.orchard` | `@schema` directive | `schemas/vehicle.schema.orchard`, relative to the document |
| `notes.orchard` | `@no-schema` | none — loaded without validation |
| `widget.orchard` | `@contained` | embedded `schema { fields { ... } }` block, stripped before validation |

With no directive and no sibling `<stem>.schema.orchard`, loading fails closed
with a `missing_schema` diagnostic.
