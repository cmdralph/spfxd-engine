-- spfx:id 8c5r0h3j8n6w
--!strict
-- Keeps the fox in view: a little ahead of where it is going and a little behind in time.

local fields = spfx.fields({
    -- Lags {} behind the fox.
    lag = spfx.range(0.18, 0, 1, "s"),
    -- Looks {} ahead at full speed.
    look_ahead = spfx.range(1.5, 0, 6, "m"),
    -- Stops at {} on the left, unless the fox gets too far away.
    leftmost = spfx.range(0, -1000, 1000, "m"),
    -- Stops at {} on the right, unless the fox gets too far away.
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
    -- The camera is this far behind its goal while the fox runs, so it sets off that much earlier. Not more
    -- than a third of the reach, or with a long lag it would leave its stops while the fox is still near.
    local early = self.reach / 3
    local behind = math.clamp(fox:get("velocity_x") * self.lag, -early, early)
    goal = math.clamp(goal, fox.x + behind - self.reach, fox.x + behind + self.reach)
    local share = if self.lag > 0 then 1 - math.exp(-dt / self.lag) else 1
    self.entity.x += (goal - self.entity.x) * share
    -- However long the lag is, and wherever the fox is put.
    self.entity.x = math.clamp(self.entity.x, fox.x - self.reach, fox.x + self.reach)
end

return Camera
