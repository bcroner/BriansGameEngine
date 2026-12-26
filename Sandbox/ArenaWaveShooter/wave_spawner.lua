local timer = 0.0
local wave = 1
function OnUpdate(dt)
    timer = timer + dt
    if timer >= 6.0 and wave <= 5 then
        timer = 0.0
        local angle = wave * 1.25
        SpawnEntity("WaveDrone_" .. tostring(wave), math.cos(angle) * 6.0, 0.5, math.sin(angle) * 6.0)
        wave = wave + 1
    end
end
