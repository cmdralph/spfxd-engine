-- spfx:id 3z2ntqsc0j4d
--!strict
-- Compiled from coin.sheet.toml. Change the sheet; this file is rebuilt.

local fields = spfx.fields({
    value = 1,
    sound_0x43gc4nqhn2 = spfx.hidden(spfx.sound("@0x43gc4nqhn2")),
})
type Self = typeof(fields)

local Sheet = { fields = fields }

function Sheet.start(self: Self)
    -- [3zt39s3d19t3] When this starts: move self y by 0.2 over 0.8 s, back and forth
    self.entity:tween({ y = self.entity.y + 0.2 }, 0.8, "in_out", "ping_pong")
end

function Sheet.on_touch(self: Self, event: TouchEvent)
    -- [0krqnwa605h5] When self touches a player: add value to game coins, play coin.wav, destroy self
    if event.other:has("player") then
        game.coins += self.value
        self.sound_0x43gc4nqhn2:play()
        self.entity:despawn()
    end
end

return Sheet
