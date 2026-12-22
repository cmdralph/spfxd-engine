-- spfx:id 5th82f7ag3bc
--!strict
-- The line above keeps references working when this file is renamed or moved.
-- The script API shown here is illustrative: it belongs to the script module.

local Player = script {
    speed = field.number(6),
    jump_height = field.number(2),
}

function Player.tick(self: typeof(Player), dt: number)
    local body = self.entity.rigid_body_2d
    body.velocity.x = input.axis("move_left", "move_right") * self.speed
    if input.pressed("jump") and body.on_floor then
        body:jump(self.jump_height)
    end
end

return Player
