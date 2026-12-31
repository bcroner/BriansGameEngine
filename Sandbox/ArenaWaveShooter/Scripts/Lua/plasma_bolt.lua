-- Plasma bolt: flies the way it was facing when fired and disappears on walls or after a while.
local SPEED = 28.0
local lifeRemaining = 1.6

function OnStart(entity)
    local f = GetForward(entity)
    SetLinearVelocity(entity, f.x * SPEED, f.y * SPEED, f.z * SPEED)
end

function OnUpdate(entity, dt)
    lifeRemaining = lifeRemaining - dt
    if lifeRemaining <= 0.0 then DestroyEntity(entity) end
end

function OnTriggerEnter(entity, other)
    if GetTag(other) == "Wall" then
        SpawnParticles("Sparks", GetPosition(entity), 10)
        DestroyEntity(entity)
    end
end
