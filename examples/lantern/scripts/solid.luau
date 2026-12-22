-- spfx:id 7s4d9g2h7m5v
--!strict
-- A box the fox cannot walk or fall through, centred on the entity. It stands in for physics, which arrives
-- in a later phase of the engine; give an entity the tag "solid" as well.

local fields = spfx.fields({
    -- Is {} wide.
    width = spfx.range(1, 0.1, 100, "m"),
    -- Is {} tall.
    height = spfx.range(1, 0.1, 100, "m"),
})

return { fields = fields }
