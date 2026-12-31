-- Sends waves of drones at the hero. The next wave starts when the last drone is gone.
local ARENA_RADIUS = 14.0
local wave, remaining, timer = 1, 4, 1.5

function OnStart(entity)
    math.randomseed(1234)
    print("Wave 1 - " .. remaining .. " drones")
end

function OnUpdate(entity, dt)
    timer = timer - dt
    if remaining > 0 and timer <= 0.0 then
        local angle = math.random() * math.pi * 2.0
        InstantiatePrefab("Sandbox/ArenaWaveShooter/Prefabs/DroneEnemy.prefab.json",
            math.cos(angle) * ARENA_RADIUS, 1.2, math.sin(angle) * ARENA_RADIUS)
        remaining = remaining - 1
        timer = math.max(0.45, 1.8 - wave * 0.12)
    elseif remaining == 0 and CountEntitiesWithTag("Enemy") == 0 then
        wave = wave + 1
        remaining = 3 + wave * 2
        timer = 2.0
        print("Wave " .. wave .. " - " .. remaining .. " drones")
    end
end
