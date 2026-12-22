-- spfx:id 0cyfw6vzskde
--!strict
-- Walks back and forth, chases a player it can see and can be hurt. Shows a sequence with tweens, an event,
-- and a helper another script may call.

local fields = spfx.fields({
    speed = spfx.range(2, 0.1, 20, "m/s"),
    -- How far it walks to each side of where it starts.
    reach = spfx.range(4, 0.5, 50, "m"),
    sight = spfx.range(6, 0, 50, "m"),
    health = spfx.int(2, 1, 100),
    hit_sound = spfx.sound("sounds/hit.wav"),

    home_x = spfx.hidden(0),

    sprite = spfx.need.sprite,
})
type Self = typeof(fields)

local Guard = { fields = fields }

local function patrol(self: Self)
    local seconds = self.reach / self.speed
    self.entity:tween({ x = self.home_x + self.reach }, seconds / 2):wait()
    while true do
        wait(0.5)
        self.sprite.flip_x = true
        self.entity:tween({ x = self.home_x - self.reach }, seconds, "in_out"):wait()
        wait(0.5)
        self.sprite.flip_x = false
        self.entity:tween({ x = self.home_x + self.reach }, seconds, "in_out"):wait()
    end
end

-- Other scripts call this: `Guard.alert(script_of(entity, Guard), who)`. The sequence belongs to the guard,
-- because `self` is the guard, so it ends when the guard does and not when the caller does.
function Guard.alert(self: Self, who: Entity)
    self:stop("patrol")
    self:run_once("chase", function()
        while who.alive and vector.magnitude(who.position - self.entity.position) < self.sight * 1.5 do
            local velocity = math.sign(who.x - self.entity.x) * self.speed * 1.5
            self.entity.x += velocity * time.step -- this write ends a patrol tween on x
            self.sprite.flip_x = velocity < 0
            wait() -- one tick
        end
        self.home_x = self.entity.x
        self:run_once("patrol", function()
            patrol(self)
        end)
    end)
end

function Guard.start(self: Self)
    self.home_x = self.entity.x
    self:run_once("patrol", function()
        patrol(self)
    end)
end

function Guard.tick(self: Self, dt: number)
    local player = nearest("player", self.entity.position, self.sight)
    if player then
        Guard.alert(self, player)
    end
end

function Guard.on_touch(self: Self, event: TouchEvent)
    if event.other:has("player") then
        send.damage(event.other, { amount = 1 })
    end
end

function Guard.on_damage(self: Self, event: DamageEvent)
    self.hit_sound:play()
    self.health -= event.amount
    if self.health <= 0 then
        self.entity:despawn() -- its sequences and tweens stop by themselves
    end
end

return Guard
