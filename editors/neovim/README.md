# orchard-dot.nvim

Neovim plugin for [dot.orchard](../../../README.md) `.orchard` files.
It starts the `orchard-dot-lsp` language server via Neovim's built-in
LSP client and adds Vim syntax highlighting. No dependencies beyond
Neovim 0.11+ itself: no plenary, no external plugins.

## Requirements

- Neovim 0.11 or newer.
- The `orchard-dot-lsp` server binary on your `PATH`, or pass its
  location through `setup({ cmd = ... })`.

## Server acquisition

Build from this repository; installing puts `orchard-dot-lsp` on
your `PATH`:

```sh
cmake -S . -B build
cmake --build build
cmake --install build --prefix ~/.local
```

Then confirm Neovim can see it: `exepath("orchard-dot-lsp")` or
`which orchard-dot-lsp` in a shell.

## Install

This directory is a plain plugin directory, so any manager works.

### lazy.nvim

```lua
{
  -- local checkout until the plugin has its own repo
  dir = "path/to/dotorchard/editors/neovim",
  ft = "orchard",
  opts = {},
  config = function(_, opts)
    require("orchard-dot").setup(opts)
  end,
}
```

### vim-plug

```vim
Plug 'path/to/dotorchard/editors/neovim', { 'for': 'orchard' }
```

```lua
-- init.lua
require("orchard-dot").setup({})
```

### packer.nvim

```lua
use({
  "path/to/dotorchard/editors/neovim",
  ft = "orchard",
  config = function()
    require("orchard-dot").setup({})
  end,
})
```

Filetype detection lives in `plugin/orchard-dot.lua`, so highlighting
works even if you never call `setup()`.

## Setup options

```lua
require("orchard-dot").setup({
  cmd = { "orchard-dot-lsp" }, -- server command (string list, as for vim.lsp.start)
  -- root_dir = "/srv/cherry", -- default: nearest `.git` ancestor, else cwd
  autostart = true,            -- start the server on FileType orchard
})
```

| Option      | Default                                            | Meaning                                                      |
| ----------- | -------------------------------------------------- | ------------------------------------------------------------ |
| `cmd`       | `{ "orchard-dot-lsp" }`                            | Server command passed to `vim.lsp.start`.                    |
| `root_dir`  | `vim.fs.root(0, { ".git" })` or `vim.fn.getcwd()` | Project root handed to `vim.lsp.start`.                      |
| `autostart` | `true`                                             | Start the server once per `orchard` buffer; `false` leaves startup to you. |

On Neovim older than 0.11 `setup()` notifies an error naming the
minimum version and does nothing else.

## Feature scope (v1)

- **Diagnostics.** The server validates open buffers on open, change,
  and save and pushes `publishDiagnostics`. Fail-closed loader
  behaviors such as `missing_schema`, `unresolved_directive`, and
  `directive_in_schema` surface as ordinary editor diagnostics.
- **Highlighting.** `syntax/orchard.vim` covers comments, directives,
  single/double-quoted strings with escapes, integers and floats
  (including exponents), booleans, keys, the `= ; : , ?` operators,
  and `{ } [ ]` delimiters.

See `doc/orchard-dot.txt` (`:help orchard-dot`) for the same
information in vimdoc form.
