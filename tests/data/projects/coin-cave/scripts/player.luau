-- spfx:id 5th82f7ag3bc
--!strict
-- The line above keeps references working when this file is renamed or moved.

local fields = spfx.fields({
    -- How fast it walks.
    speed = spfx.range(6, 0, 20, "m/s"),
    -- How high a jump goes.
    jump_height = spfx.range(2, 0, 10, "m"),
    -- How hard it's pulled down.
    gravity = spfx.range(25, 1, 100, "m/s²"),
    -- The height it stands on.
    ground = spfx.range(1, -100, 100, "m"),

    rise = spfx.unsaved(spfx.hidden(0)),
    sprite = spfx.need.sprite,
})
type Self = typeof(fields)

local Player = { fields = fields }

function Player.tick(self: Self, dt: number)
    local move = input.axis("move_left", "move_right")
    self.entity.x += move * self.speed * dt
    if move ~= 0 then
        self.sprite.flip_x = move < 0
    end

    if input.pressed("jump") and self.entity.y <= self.ground then
        self.rise = math.sqrt(2 * self.gravity * self.jump_height)
    end
    self.rise -= self.gravity * dt
    self.entity.y = math.max(self.ground, self.entity.y + self.rise * dt)
    if self.entity.y <= self.ground then
        self.rise = 0
    end
end

return Player
