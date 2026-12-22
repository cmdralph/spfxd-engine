-- spfx:id 5s9vfeb62khg
--!strict
-- Compiled from test.sheet.toml. Change the sheet; this file is rebuilt.

local fields = spfx.fields({
    open_height = 2,
    closed_y = spfx.hidden(0),
    open = false,
    every_1111111111r2 = spfx.hidden(0),
})
type Self = typeof(fields)

local Sheet = { fields = fields }

function Sheet.start(self: Self)
    -- [1111111111r1] When this starts: set closed_y to self.y
    self.closed_y = self.entity.y
end

function Sheet.tick(self: Self, dt: number)
    -- [1111111111r2] Every 0.25 s, if count("coin") is 0 and open isn't true: set open to true
    self.every_1111111111r2 += dt
    if self.every_1111111111r2 + dt / 2 >= 0.25 then
        self.every_1111111111r2 = math.min(self.every_1111111111r2 - 0.25, dt)
        if count("coin") == 0
            and not self.open then
            self.open = true
        -- [1111111111r3] Otherwise, if use was just pressed: write "{count('coin')} coins are still missing" to the log
        elseif input.pressed("use") then
            print(`{count("coin")} coins are still missing`)
        end
    end
    -- [1111111111r4] If open is true and its y is less than closed_y + open_height: add 2 * dt to its y
    if self.open
        and self.entity.y < self.closed_y + self.open_height then
        self.entity.y += 2 * dt
    end
end

return Sheet
