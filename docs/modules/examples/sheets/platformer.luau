-- spfx:id 0gqnmf2kdpb0
--!strict
-- Compiled from platformer.sheet.toml. Change the sheet; this file is rebuilt.

local fields = spfx.fields({
    speed = 6,
    jump_speed = 11,
    coyote_time = 0.1,
    air_time = spfx.hidden(0),
    body = spfx.need.body,
    sprite = spfx.need.sprite,
    sound_6k31czt5gevq = spfx.hidden(spfx.sound("@6k31czt5gevq")),
})
type Self = typeof(fields)

local Sheet = { fields = fields }

function Sheet.tick(self: Self, dt: number)
    -- [854yg4gfdexz] Every tick: set self velocity x to input axis(move_left, move_right) * speed
    self.body.velocity_x = input.axis("move_left", "move_right") * self.speed
    -- [0y3zh6dzjjxx] If self velocity x < 0: set self is mirrored to true
    if self.body.velocity_x < 0 then
        self.sprite.flip_x = true
    -- [3zzs1a0zwsk9] Otherwise, if self velocity x > 0: set self is mirrored to false
    elseif self.body.velocity_x > 0 then
        self.sprite.flip_x = false
    end
    -- [463j9fhvmcqv] If self is on the floor: set air_time to 0
    if self.body.on_floor then
        self.air_time = 0
    -- [8s7aa4dzewnw] Otherwise: add dt to air_time
    else
        self.air_time += dt
    end
    -- [9c1trtdrhn3z] If jump was just pressed and air_time <= coyote_time: jump
    if input.pressed("jump")
        and self.air_time <= self.coyote_time then
        self.body.velocity_y = self.jump_speed
        self.air_time = 1
        self.sound_6k31czt5gevq:play()
    end
end

return Sheet
