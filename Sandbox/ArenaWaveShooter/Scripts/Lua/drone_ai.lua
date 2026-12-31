-- Seeker drone: flies at the hero, takes two hits.
local SPEED = 4.6
local hoverTime, hp = 0.0, 2

function OnStart(entity)
    hoverTime = math.random() * 6.28
    PlayAnimation(entity, "HoverIdle", 0.2)
end

function OnUpdate(entity, dt)
    hoverTime = hoverTime + dt * 4.0
    local player = FindEntityByTag("Player")
    if not player then
        SetLinearVelocity(entity, 0.0, 0.0, 0.0)
        return
    end
    local me, target = GetPosition(entity), GetPosition(player)
    local dx, dz = target.x - me.x, target.z - me.z
    local dist = math.sqrt(dx * dx + dz * dz)
    if dist > 0.1 then
        SetForward(entity, dx, 0.0, dz)
        SetLinearVelocity(entity, dx / dist * SPEED, math.sin(hoverTime) * 0.8, dz / dist * SPEED)
    end
end

function OnTriggerEnter(entity, other)
    if GetTag(other) ~= "Projectile" then return end
    DestroyEntity(other)
    hp = hp - 1
    EmitNarrativeEvent("COMBAT_HIT", "protagonist", "antagonist", 0.18)
    SpawnParticles("Sparks", GetPosition(entity), hp > 0 and 8 or 24)
    if hp > 0 then return end
    PlaySound("Sandbox/ArenaWaveShooter/Audio/explode.wav", GetPosition(entity), 0.8)
    NotifyCSharp("ArenaWaveShooter.WaveDirector", "RegisterKill", 100)
    EmitNarrativeEvent("VICTORY", "protagonist", "antagonist", 0.30)
    DestroyEntity(entity)
end
