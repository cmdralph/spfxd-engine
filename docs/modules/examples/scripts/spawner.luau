-- spfx:id 5c8sp3804gva
--!strict
-- Sends waves of guards. Shows require, a prefab field, script_of, wait_until and a state table.

local Guard = require("./guard")
local waves = require("./lib/waves")

local fields = spfx.fields({
    -- What to spawn. The prefab must have the guard script.
    enemy = spfx.prefab("prefabs/guard.prefab"),
    spread = spfx.range(2, 0, 20, "m"),
    first_delay = spfx.range(1, 0, 30, "s"),

    wave = spfx.int(1, 1),

    -- Kept in Luau only: not shown, not saved.
    alive = spfx.state({} :: { Entity }),
})
type Self = typeof(fields)

local Spawner = { fields = fields }

local function all_gone(list: { Entity }): boolean
    for i = #list, 1, -1 do
        if not list[i].alive then
            table.remove(list, i)
        end
    end
    return #list == 0
end

local function send_wave(self: Self, wave: waves.Wave)
    for i = 1, wave.count do
        local offset = vector.create((i - (wave.count + 1) / 2) * self.spread, 0, 0)
        local enemy = spawn(self.enemy, self.entity.position + offset)
        local guard = script_of(enemy, Guard)
        if guard then
            guard.speed = wave.speed
        end
        table.insert(self.alive, enemy)
        wait(wave.gap)
    end
end

function Spawner.start(self: Self)
    wait(self.first_delay) -- start may wait
    while true do
        send_wave(self, waves.get(self.wave))
        wait_until(function()
            return all_gone(self.alive)
        end)
        self.wave += 1
        wait(2)
    end
end

return Spawner
