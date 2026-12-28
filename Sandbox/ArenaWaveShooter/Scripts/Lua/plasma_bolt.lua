-- PlasmaBolt projectile script
local boltSpeed = 28.0
local lifeRemaining = 1.6

function OnStart(entity)
    local fwd = GetForward(entity)
    SetLinearVelocity(entity, fwd.x * boltSpeed, fwd.y * boltSpeed, fwd.z * boltSpeed)
end

function OnUpdate(entity, dt)
    lifeRemaining = lifeRemaining - dt
    if lifeRemaining <= 0.0 then
        DestroyEntity(entity)
    end
end

function OnTriggerEnter(entity, other)
    local tag = GetTag(other)
    if tag == "Wall" then
        SpawnParticles("Sparks", GetPosition(entity), 10)
        DestroyEntity(entity)
    end
end
