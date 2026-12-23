-- spfx:id 8c5r0h3j8n6w
--!strict
-- Keeps the fox in view: a little ahead of where it is going and a little behind in time.

local fields = spfx.fields({
    -- Lags {} behind the fox.
    lag = spfx.range(0.18, 0, 1, "s"),
    -- Looks {} ahead at full speed.
    look_ahead = spfx.range(1.5, 0, 6, "m"),
    -- Never goes left of {}.
    leftmost = spfx.range(0, -1000, 1000, "m"),
    -- Never goes right of {}.
    rightmost = spfx.range(19, -1000, 1000, "m"),
    -- Never lets the fox get further than {} from the middle.
    reach = spfx.range(4, 1, 20, "m"),
})
type Self = typeof(fields)

local Camera = { fields = fields, order = 10 }

function Camera.tick(self: Self, dt: number)
    local fox = nearest("player", self.entity.position)
    if not fox then
        return
    end
    local ahead = fox:get("velocity_x") / math.max(fox:get("speed"), 1) * self.look_ahead
    local goal = math.clamp(fox.x + ahead, self.leftmost, self.rightmost)
    goal = math.clamp(goal, fox.x - self.reach, fox.x + self.reach)
    local share = if self.lag > 0 then 1 - math.exp(-dt / self.lag) else 1
    self.entity.x += (goal - self.entity.x) * share
end

return Camera
