-- spfx:id 5s9vfeb62khg
--!strict
-- Compiled from door.sheet.toml. Change the sheet; this file is rebuilt.

local fields = spfx.fields({
    coins_needed = 3,
    open_height = 2,
    once_5t4c4qm0q25n = spfx.hidden(false),
    body = spfx.need.body,
    sound_47mf3ac1njh9 = spfx.hidden(spfx.sound("@47mf3ac1njh9")),
})
type Self = typeof(fields)

local Sheet = { fields = fields }

function Sheet.on_touch(self: Self, event: TouchEvent)
    -- [5t4c4qm0q25n] When self touches a player, if game coins >= coins_needed (only once)
    if event.other:has("player") then
        if game.coins >= self.coins_needed then
            if not self.once_5t4c4qm0q25n then
                self.once_5t4c4qm0q25n = true
                self:run_once("5t4c4qm0q25n", function()
                    self.entity:tween({ y = self.entity.y + self.open_height }, 0.5, "out"):wait()
                    self.sound_47mf3ac1njh9:play()
                    self.body.disabled = true
                    -- [9kebjkktezyv] If game coins >= 10: log
                    if game.coins >= 10 then
                        print(`Show-off: {game.coins} coins`)
                    end
                end)
            end
        -- [58rdzt3fmr0v] Otherwise: log how many coins are missing
        else
            print(`Need {self.coins_needed - game.coins} more coins`)
        end
    end
end

return Sheet
