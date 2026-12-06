# Harbor example

A small service platform worked as a realistic `.orchard` project: three
schemas composed with `@import`, three documents validated against them.

```
harbor/
  schemas/
    common.schema.orchard    # shared `pub` primitives (address, tls, port alias, region enum)
    service.schema.orchard   # selective import + per-service fields
    fleet.schema.orchard     # selective import + service list
  services/
    auth.orchard             # full-featured service (see defaults fill in)
    api.orchard              # minimal service (defaults do the work)
  fleet.orchard              # the fleet (references both services)
```

Run from the repository root:

```sh
./build/examples/example examples/harbor/fleet.orchard
./build/examples/example --check examples/harbor/services/auth.orchard
```

Things to try:

- Change `api.orchard`'s region to `"moon"` and reload: a `not_one_of`
  error with the offending line.
- Set `auth.orchard`'s `proxy_port` to `70000`: the shared `port` alias
  enforces the 1..65535 range.
- Set `fleet.orchard`'s `failover_region` to `"moon"`: the shared `region`
  enum only accepts its declared members.
- Add `internal_revision = 1;` to a document and import it: private
  fields are invisible, so validation reports `unknown_key`.
- Import `{ does_not_exist }` from `common`: the schema fails with the
  missing name underlined.
- Make two schemas import each other: `import_cycle` with the chain noted.
- Open `fleet.orchard` in VS Code or Neovim with `orchard-dot-lsp`
  running: the same diagnostics appear as squiggles while you type.
