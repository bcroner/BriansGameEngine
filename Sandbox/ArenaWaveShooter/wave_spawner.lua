-- Sends waves of drones at the hero. The next wave starts when the last drone is gone.
local ARENA_RADIUS = 14.0
local MIN_PLAYER_DISTANCE = 6.0
local wave, remaining, timer = 1, 4, 1.5

-- Never appear on top of the hero: try again until there is time to react.
local function spawnPoint()
    local player = FindEntityByTag("Player")
    local x, z
    for _ = 1, 32 do
        local angle = math.random() * math.pi * 2.0
        x, z = math.cos(angle) * ARENA_RADIUS, math.sin(angle) * ARENA_RADIUS
        if not player then break end
        local p = GetPosition(player)
        if (p.x - x) ^ 2 + (p.z - z) ^ 2 >= MIN_PLAYER_DISTANCE ^ 2 then break end
    end
    return x, z
end

function OnStart(entity)
    math.randomseed(1234)
    print("Wave 1 - " .. remaining .. " drones")
end

function OnUpdate(entity, dt)
    timer = timer - dt
    if remaining > 0 and timer <= 0.0 then
        local x, z = spawnPoint()
        InstantiatePrefab("Sandbox/ArenaWaveShooter/Prefabs/DroneEnemy.prefab.json", x, 1.2, z)
        remaining = remaining - 1
        timer = math.max(0.45, 1.8 - wave * 0.12)
    elseif remaining == 0 and CountEntitiesWithTag("Enemy") == 0 then
        wave = wave + 1
        remaining = 3 + wave * 2
        timer = 2.0
        print("Wave " .. wave .. " - " .. remaining .. " drones")
    end
end
