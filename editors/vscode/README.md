# dot.orchard (VSCode extension)

Language support for the `.orchard` config format: syntax highlighting plus
live diagnostics from the `orchard-dot-lsp` language server.

## Requirements

The `orchard-dot-lsp` stdio language server binary must be available. Either
put it on your `PATH`, or point the `orchardDotLsp.serverPath` setting at it:

```json
{
  "orchardDotLsp.serverPath": "/path/to/orchard-dot-lsp"
}
```

To see the LSP traffic, set `orchardDotLsp.trace` to `messages` or `verbose`.

Works in Restricted Mode (single-file windows without a workspace folder):
the extension declares `untrustedWorkspaces` support, so highlighting and
diagnostics stay on everywhere.

## Features

- TextMate grammar (`source.orchard`) for comments, directives, strings,
  numbers, booleans, keys, sections, and punctuation.
- Starts `orchard-dot-lsp` over stdio and forwards open/change/save events;
  server `publishDiagnostics` appear as editor squiggles.
- Shows a one-time warning if the server process fails to spawn.

## Scope (v1)

Diagnostics + highlighting only. No completion, hover, formatting, or
schema-aware intelligence beyond what the server publishes.
