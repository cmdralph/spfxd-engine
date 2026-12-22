-- spfx:id 5s9vfeb62khg
--!strict
-- Compiled from test.sheet.toml. Change the sheet; this file is rebuilt.

local fields = spfx.fields({
    score = 0,
    goal = 7,
    reach = spfx.hidden(0.75),
    once_1111111111r3 = spfx.hidden(false),
    sprite = spfx.need.sprite,
})
type Self = typeof(fields)

local Sheet = { fields = fields }

function Sheet.tick(self: Self, dt: number)
    -- [1111111111r1] Always: set coin to nearest("coin", self.position)
    do
        local coin: Entity = nil :: any
        coin = nearest("coin", self.entity.position) :: Entity
        -- [1111111111r2] If coin and vector.magnitude(coin.position …: add 1 to score, then destroy coin
        if coin ~= nil and coin.alive and vector.magnitude(coin.position - self.entity.position) < self.reach then
            self.score += 1
            coin:despawn()
        end
    end
    -- [1111111111r3] If score is at least goal (only once): write "You found all {goal} coins!" to the log, wait 2 s, then set its color to color.yellow
    if self.score >= self.goal then
        if not self.once_1111111111r3 then
            self.once_1111111111r3 = true
            self:run_once("1111111111r3", function()
                print(`You found all {self.goal} coins!`)
                wait(2)
                self.sprite.color = color.yellow
            end)
        end
    end
end

return Sheet
