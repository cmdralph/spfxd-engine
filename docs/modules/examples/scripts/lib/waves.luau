-- spfx:id 05rjfj2xbahw
--!strict
-- A plain module: shared data and functions, run once per world. It may not touch the world while loading.

export type Wave = { count: number, gap: number, speed: number }

local list: { Wave } = {
    { count = 2, gap = 1.0, speed = 1.5 },
    { count = 3, gap = 0.8, speed = 2.0 },
    { count = 5, gap = 0.5, speed = 2.5 },
}

local Waves = {}

-- Waves after the last one repeat it, one enemy larger each time.
function Waves.get(index: number): Wave
    if index <= #list then
        return list[index]
    end
    local last = list[#list]
    return { count = last.count + index - #list, gap = last.gap, speed = last.speed }
end

return Waves
