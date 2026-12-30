-- ArenaWaveShooter Player Controller (Keyboard/Mouse + LAN Phone Gamepad + Fire TV Strike)
local moveSpeed = 9.5
local fireCooldown = 0.0
local dashCooldown = 0.0
local facing = { x = 0.0, y = 0.0, z = -1.0 }

function OnStart(entity)
    if EmitNarrativeEvent then
        EmitNarrativeEvent("DISCOVERY", "protagonist", "world", 0.25)
    end
end

function OnUpdate(entity, dt)
    fireCooldown = math.max(0.0, fireCooldown - dt)
    dashCooldown = math.max(0.0, dashCooldown - dt)

    local ix, iz = 0.0, 0.0
    if IsKeyDown and IsKeyDown("W") then iz = iz - 1.0 end
    if IsKeyDown and IsKeyDown("S") then iz = iz + 1.0 end
    if IsKeyDown and IsKeyDown("A") then ix = ix - 1.0 end
    if IsKeyDown and IsKeyDown("D") then ix = ix + 1.0 end

    local padFire, padDash = false, false
    if GetRemoteMove then
        local rx, rz, rFire, rDash = GetRemoteMove()
        if math.abs(rx) > 0.12 or math.abs(rz) > 0.12 then
            ix = rx
            iz = rz
        end
        padFire = rFire
        padDash = rDash
    end

    local len = math.sqrt(ix * ix + iz * iz)
    if len > 0.01 then
        facing.x = ix / len
        facing.z = iz / len
        SetLinearVelocity(entity, facing.x * moveSpeed, 0.0, facing.z * moveSpeed)
    else
        SetLinearVelocity(entity, 0.0, 0.0, 0.0)
    end

    -- Dash via LeftShift or Phone Gamepad B-button
    if ((IsKeyDown and IsKeyDown("LeftShift")) or padDash) and dashCooldown  Plasma Nova Shockwave + Narrative Tension Surge
    if ConsumeFireTvStrike and ConsumeFireTvStrike() then
        local pos = GetPosition(entity)
        if SpawnParticles then
            SpawnParticles("PlasmaNova", pos, 48)
        end
        if EmitNarrativeEvent then
            EmitNarrativeEvent("COMBAT_HIT", "protagonist", "antagonist", 0.45)
        end
    end
end
