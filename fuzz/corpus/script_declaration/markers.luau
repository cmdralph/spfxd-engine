local f = spfx.fields({
  -- Doc
  -- Has {} of it.
  a = spfx.was("b", spfx.hidden(spfx.range(-1, -2.5, 2, "m"))),
  --[[ x ]] c = spfx.choice("x", "y"),
  d = color.hex("#ff880040"), e = spfx.text([=[q]=], 9),
  g = vector.create(1e3, 0x1f, .5) })
local M = { fields = f }
M.order = 3
function M:update() end
return M
