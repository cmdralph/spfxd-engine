-- spfx:id 0d2f4h6j8k1m
--!strict
-- Far things seem to move more slowly than near ones: this one follows the camera most of the way.

local fields = spfx.fields({
    -- Scrolls by {} of the camera's speed.
    scroll = spfx.range(0.2, 0, 1),

    start = spfx.unsaved(spfx.hidden(0)),
})
type Self = typeof(fields)

-- After the camera has moved.
local Parallax = { fields = fields, order = 20 }

function Parallax.start(self: Self)
    self.start = self.entity.x
end

function Parallax.tick(self: Self, dt: number)
    local camera = nearest("camera", self.entity.position)
    if camera then
        self.entity.x = self.start + camera.x * (1 - self.scroll)
    end
end

return Parallax
