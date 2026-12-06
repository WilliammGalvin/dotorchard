-- Filetype detection for `.orchard` files.
--
-- Kept separate from `lua/orchard-dot/init.lua` on purpose: highlighting
-- works even when the user never calls `require("orchard-dot").setup()`.
-- This file must not start the language server.

if vim.filetype ~= nil and vim.filetype.add ~= nil then
  vim.filetype.add({ extension = { orchard = "orchard" } })
end
