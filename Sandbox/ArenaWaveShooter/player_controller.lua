local t = 0.0
function OnUpdate(dt)
    t = t + dt
    local pos = GetPosition(EntityID)
    pos.y = 0.75 + math.abs(math.sin(t * 3.0)) * 0.25
    SetPosition(EntityID, pos.x, pos.y, pos.z)
end
