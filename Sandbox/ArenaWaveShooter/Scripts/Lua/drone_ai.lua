-- SeekerDrone AI behavior (BriansGameEngine Lua Scripting Bridge)
local speed = 4.6
local hoverTime = 0.0
local hp = 2

function OnStart(entity)
    hoverTime = math.random() * 6.28
    if PlayAnimation then
        PlayAnimation(entity, "HoverIdle", 0.2)
    end
end

function OnUpdate(entity, dt)
    hoverTime = hoverTime + dt * 4.0
    local player = FindEntityByTag("Player")
    if not player then return end

    local myPos = GetPosition(entity)
    local targetPos = GetPosition(player)

    local dx = targetPos.x - myPos.x
    local dz = targetPos.z - myPos.z
    local dist = math.sqrt(dx * dx + dz * dz)

    if dist > 0.1 then
        local vx = (dx / dist) * speed
        local vz = (dz / dist) * speed
        local vy = math.sin(hoverTime) * 1.4
        SetLinearVelocity(entity, vx, vy, vz)
    end
end

function OnTriggerEnter(entity, other)
    if GetTag(other) == "Projectile" then
        hp = hp - 1
        DestroyEntity(other)
        if hp <= 0 then
            SpawnParticles("Sparks", GetPosition(entity), 24)
            NotifyCSharp("ArenaWaveShooter.WaveDirector", "RegisterKill", 100)
            DestroyEntity(entity)
        end
    end
end
