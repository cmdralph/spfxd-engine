-- spfx:id 4c0nv7hg2m5t
--!strict
-- A coin that turns on the spot until a player comes close enough to take it.

local fields = spfx.fields({
    -- What it's worth.
    value = spfx.int(1, 1, 100),
    -- How close a player must come.
    reach = spfx.range(0.6, 0.1, 5, "m"),
    -- How fast it turns.
    turn = spfx.range(180, 0, 720, "°/s"),
})
type Self = typeof(fields)

local Coin = { fields = fields }

function Coin.tick(self: Self, dt: number)
    self.entity.rotation += vector.create(0, self.turn * dt, 0)
    if nearest("player", self.entity:world_position(), self.reach) then
        self.entity:despawn()
    end
end

return Coin
