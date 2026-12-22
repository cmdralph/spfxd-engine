-- spfx:id 6f3x8f1g6k4t
--!strict
-- The fox: it runs and jumps, carrying a lantern. Everything in spfx.fields shows in the inspector, and the
-- comment above a line says what the value does.
--
-- The engine has no physics yet (it arrives in a later phase), so this script does its own simple ground
-- check: everything tagged "solid" is a box, sized by the solid script on it. The fox's position is its feet.

local fields = spfx.fields({
    -- Runs {} at top speed.
    speed = spfx.range(6, 0, 20, "m/s"),
    -- Speeds up at {}.
    acceleration = spfx.range(45, 1, 300, "m/s²"),
    -- Stops at {}.
    braking = spfx.range(60, 1, 300, "m/s²"),
    -- Jumps {} high.
    jump_height = spfx.range(2.5, 0, 8, "m"),
    -- Is pulled down at {} on the way up.
    gravity = spfx.range(28, 1, 100, "m/s²"),
    -- Falls {} times as hard as it rises.
    fall_gravity = spfx.range(1.6, 1, 4),
    -- Letting go of jump early keeps {} of the upward speed.
    jump_cut = spfx.range(0.5, 0, 1),
    -- Can still jump {} after walking off a ledge.
    coyote_time = spfx.range(0.1, 0, 0.5, "s"),
    -- A jump pressed {} before landing still counts.
    jump_buffer = spfx.range(0.12, 0, 0.5, "s"),
    -- Shows {} pictures a second while running.
    run_animation = spfx.range(12, 1, 30),
    -- Bumps into things as a box {} wide.
    width = spfx.range(0.7, 0.1, 4, "m"),
    -- Bumps into things as a box {} tall.
    height = spfx.range(1.2, 0.1, 4, "m"),
    -- Coins picked up so far: {}.
    coins = spfx.int(0, 0, 999),

    velocity_x = spfx.unsaved(spfx.hidden(0)),
    velocity_y = spfx.unsaved(spfx.hidden(0)),
    on_ground = spfx.unsaved(spfx.hidden(false)),
    -- Seconds since it last stood on something, and since jump was last pressed.
    air_time = spfx.unsaved(spfx.hidden(60)),
    asked_ago = spfx.unsaved(spfx.hidden(60)),
    strides = spfx.unsaved(spfx.hidden(0)),

    sprite = spfx.need.sprite,
})
type Self = typeof(fields)

local Fox = { fields = fields }

-- How far a box may sink into another and still count as resting on it: rounding, not a feel value.
local SLACK = 0.001

local function steer(self: Self, dt: number)
    local move = input.axis("move_left", "move_right")
    local rate = if move ~= 0 then self.acceleration else self.braking
    self.velocity_x += math.clamp(move * self.speed - self.velocity_x, -rate * dt, rate * dt)
    if move ~= 0 then
        self.sprite.flip_x = move < 0
        -- The lantern is in the fox's front paw, so it changes sides with it.
        local lantern = self.entity:find("Lantern")
        if lantern then
            lantern.x = math.abs(lantern.x) * math.sign(move)
        end
    end
end

local function jump(self: Self, dt: number)
    self.asked_ago = if input.pressed("jump") then 0 else self.asked_ago + dt
    self.air_time = if self.on_ground then 0 else self.air_time + dt
    if self.asked_ago <= self.jump_buffer and self.air_time <= self.coyote_time then
        self.velocity_y = math.sqrt(2 * self.gravity * self.jump_height)
        self.asked_ago = 60
        self.air_time = 60
    end
    if input.released("jump") and self.velocity_y > 0 then
        self.velocity_y *= self.jump_cut
    end
    local pull = if self.velocity_y < 0 then self.gravity * self.fall_gravity else self.gravity
    self.velocity_y -= pull * dt
end

-- Moves sideways, then up or down, stopping at the first face of a solid box in the way.
local function collide(self: Self, dt: number)
    local x, y = self.entity.x, self.entity.y
    local next_x = x + self.velocity_x * dt
    for solid in each("solid") do
        local at = solid:world_position()
        local reach = (solid:get("width") + self.width) / 2
        local half = solid:get("height") / 2
        if y < at.y + half - SLACK and y + self.height > at.y - half + SLACK and math.abs(next_x - at.x) < reach then
            next_x = if x <= at.x then at.x - reach else at.x + reach
            self.velocity_x = 0
        end
    end

    local next_y = y + self.velocity_y * dt
    self.on_ground = false
    for solid in each("solid") do
        local at = solid:world_position()
        local reach = (solid:get("width") + self.width) / 2
        local half = solid:get("height") / 2
        if math.abs(next_x - at.x) < reach - SLACK then
            local top, bottom = at.y + half, at.y - half
            if self.velocity_y <= 0 and y >= top - SLACK and next_y <= top then
                next_y = top
                self.velocity_y = 0
                self.on_ground = true
            elseif self.velocity_y > 0 and y + self.height <= bottom + SLACK and next_y + self.height >= bottom then
                next_y = bottom - self.height
                self.velocity_y = 0
            end
        end
    end
    self.entity.x = next_x
    self.entity.y = next_y
end

local function animate(self: Self, dt: number)
    if not self.on_ground then
        self.sprite.frame = if self.velocity_y > 0 then 6 else 7
    elseif math.abs(self.velocity_x) > 0.5 then
        self.strides += dt * self.run_animation
        self.sprite.frame = 2 + math.floor(self.strides) % 4
    else
        self.sprite.frame = math.floor(time.now * 2) % 2
    end
end

function Fox.tick(self: Self, dt: number)
    steer(self, dt)
    jump(self, dt)
    collide(self, dt)
    animate(self, dt)
end

return Fox
