-- spfx:id 4kdjwbhp1g20
--!strict
-- Uses every kind of field and most of what a script can do. It must check without an error.

local fields = spfx.fields({
    -- How fast it walks.
    -- Zero stands still.
    speed = spfx.range(6, 0, 20, "m/s"),
    lives = spfx.int(3, 0, 9),
    awake = true,
    title = "walker",
    note = spfx.text("", 300),
    mode = spfx.choice("idle", "walk", "in the air"),
    home = vector.create(1, 2, 0),
    tint = color.hex("#ff8800"),
    target = spfx.entity(),
    picture = spfx.image("art/hero.png"),
    air_time = spfx.hidden(0),
    clicks = spfx.unsaved(spfx.hidden(spfx.int(0))),
    reach = spfx.was("range", 4.5),
    seen = spfx.state({} :: { Entity }),
    sprite = spfx.need.sprite,
})
type Self = typeof(fields)

local Walker = { fields = fields, order = -5 }

local function flash(self: Self)
    for _ = 1, 3 do
        self.sprite.color = color.red
        wait(0.1)
        self.sprite.color = self.tint
        wait()
    end
end

function Walker.hurt(self: Self, amount: number)
    self.lives -= amount
    self:run_once("flash", function()
        flash(self)
    end)
    if self.lives <= 0 then
        self.entity:despawn()
    end
end

function Walker.start(self: Self)
    self.home = self.entity.position
    self.entity.name = self.title
    wait_until(function()
        return self.awake
    end)
end

function Walker.tick(self: Self, dt: number)
    local move = input.axis("left", "right")
    self.entity.x += move * self.speed * dt
    if move ~= 0 then
        self.sprite.flip_x = move < 0
        self.mode = "walk"
    end
    if input.pressed("jump") then
        self.air_time = time.now
        self.clicks += 1
        self:run(function()
            wait(1)
            self:stop("flash")
        end)
    end
    if self.target.alive then
        self.target:teleport(self.home + vector.create(0, 1, 0))
        self.target.parent = nil
    end

    local near = nearest("player", self.entity:world_position(), self.reach)
    if near and near.robot_arm then
        near.robot_arm.velocity_x = 0
        near.robot_arm.mood = "angry"
    end
    for enemy in each("enemy") do
        if enemy ~= self.entity and not enemy:has("sprite") then
            enemy:add("sprite", { flip_x = true })
            enemy:set("speed", enemy:get("speed") * 2)
            table.insert(self.seen, enemy)
        end
    end
    local hand = self.entity:find("arm/hand")
    if hand then
        hand.angle = 45
        hand:paint(color.rgb(1, 0.5, 0))
    end
    for _, child in self.entity:children() do
        child.active = count("enemy") > 0
    end
    quake(math.random(), false)
    print(self.title, #self.seen, self.sprite.image == self.picture)
end

function Walker.frame(self: Self, dt: number)
    self.entity.scale = vector.one * (1 + math.sin(time.now) * dt)
end

return Walker
