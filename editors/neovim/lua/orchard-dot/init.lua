-- orchard-dot.nvim entry point: filetype wiring plus `dotorchard lsp` startup.
--
-- Usage with a plugin manager (lazy.nvim):
--
--   { "your-fork/orchard-dot.nvim", opts = {} }
--
-- or explicitly:
--
--   require("orchard-dot").setup({ cmd = { "dotorchard", "lsp" } })

local M = {}

local augroup_name = "OrchardDotLsp"

--- Default project root: nearest `.git` ancestor of the current buffer, else cwd.
---@return string
local function default_root_dir()
  local found = vim.fs.root(0, { ".git" })
  if found ~= nil then
    return found
  end
  return vim.fn.getcwd()
end

--- Start (or attach to) the orchard-dot language server for one buffer.
---@param bufnr integer
---@param cmd string[] server command, e.g. `{ "dotorchard", "lsp" }`
---@param root_dir string
local function start_server(bufnr, cmd, root_dir)
  vim.lsp.start({
    name = "orchard-dot",
    cmd = cmd,
    root_dir = root_dir,
    settings = {},
  }, { bufnr = bufnr })
end

--- Configure the plugin.
---
--- All fields are optional:
---   cmd       server command (default `{ "dotorchard", "lsp" }`)
---   root_dir  project root (default: nearest `.git` ancestor, else cwd)
---   autostart start the server on `FileType orchard` (default `true`)
---@param opts table|nil
function M.setup(opts)
  if vim.lsp == nil or vim.lsp.start == nil then
    vim.notify(
      "orchard-dot: vim.lsp is unavailable; the orchard-dot plugin requires Neovim 0.11+",
      vim.log.levels.ERROR
    )
    return
  end

  opts = opts or {}
  local cmd = opts.cmd or { "dotorchard", "lsp" }
  local root_dir = opts.root_dir or default_root_dir()
  local autostart = opts.autostart
  if autostart == nil then
    autostart = true
  end

  -- Map the `.orchard` extension to the `orchard` filetype. Repeating
  -- setup() just re-registers the same mapping, which is harmless.
  vim.filetype.add({ extension = { orchard = "orchard" } })

  if not autostart then
    return
  end

  -- `clear = true` keeps repeat setup() calls from stacking duplicate
  -- autocmds.
  local group = vim.api.nvim_create_augroup(augroup_name, { clear = true })
  vim.api.nvim_create_autocmd("FileType", {
    group = group,
    pattern = "orchard",
    desc = "Start the orchard-dot language server",
    callback = function(args)
      start_server(args.buf, cmd, root_dir)
    end,
  })
end

return M
