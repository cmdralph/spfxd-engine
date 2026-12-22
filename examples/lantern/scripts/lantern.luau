-- spfx:id 9k6n1j4k9p7x
--!strict
-- The flame in the fox's lantern: its light flickers a little.

local fields = spfx.fields({
    -- Burns with {} times the light of a plain lamp.
    brightness = spfx.range(1.8, 0.1, 10),
    -- Flickers by {} of its brightness.
    flicker = spfx.range(0.12, 0, 0.5),
    -- Flickers about {} times a second.
    flicker_rate = spfx.range(7, 0, 30),

    light = spfx.need.light,
})
type Self = typeof(fields)

local Lantern = { fields = fields }

function Lantern.tick(self: Self, dt: number)
    local wobble = math.noise(time.now * self.flicker_rate, 0.5)
    self.light.energy = math.max(0.001, self.brightness * (1 + wobble * self.flicker))
end

return Lantern
