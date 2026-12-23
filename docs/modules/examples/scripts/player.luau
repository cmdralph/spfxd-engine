-- spfx:id 4kdjwbhp1g20
--!strict
-- A platformer character. Everything in spfx.fields shows in the inspector; the comment above a line is
-- its tooltip.

local fields = spfx.fields({
    -- How fast you run, in metres per second.
    speed = spfx.range(6, 0, 20, "m/s"),
    -- Upward speed at the start of a jump.
    jump_speed = spfx.range(11, 0, 40, "m/s"),
    -- How long after walking off a ledge you can still jump.
    coyote_time = spfx.range(0.1, 0, 0.5, "s"),
    lives = spfx.int(3, 0, 9),
    jump_sound = spfx.sound("sounds/jump.wav"),

    air_time = spfx.hidden(0),

    body = spfx.need.body,
    sprite = spfx.need.sprite,
})
type Self = typeof(fields)

local Player = { fields = fields }

function Player.tick(self: Self, dt: number)
    local move = input.axis("move_left", "move_right")
    self.body.velocity_x = move * self.speed
    if move ~= 0 then
        self.sprite.flip_x = move < 0
    end

    self.air_time = if self.body.on_floor then 0 else self.air_time + dt
    if input.pressed("jump") and self.air_time <= self.coyote_time then
        self.body.velocity_y = self.jump_speed
        self.air_time = 1
        self.jump_sound:play()
    end
end

function Player.on_damage(self: Self, event: DamageEvent)
    self.lives -= event.amount
    -- A second hit during the flash does not start a second one.
    self:run_once("flash", function()
        for _ = 1, 3 do
            self.sprite.color = color.red
            wait(0.1)
            self.sprite.color = color.white
            wait(0.1)
        end
    end)
    if self.lives <= 0 then
        self.entity:despawn()
    end
end

return Player
