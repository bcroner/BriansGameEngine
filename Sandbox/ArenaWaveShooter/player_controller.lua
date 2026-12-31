-- Arena hero. Keyboard: WASD move, Space (or left mouse) fire, Left Shift dash.
-- A phone gamepad works too when GenerativeGaming is running.
local MOVE_SPEED, DASH_SPEED = 9.5, 26.0
local FIRE_DELAY, DASH_DELAY, DASH_TIME = 0.16, 1.1, 0.14

local fireCooldown, dashCooldown, dashTime = 0.0, 0.0, 0.0
local facingX, facingZ = 0.0, -1.0
local hurtCooldown = 0.0
local hp = 100

function OnStart(entity)
    EmitNarrativeEvent("DISCOVERY", "protagonist", "world", 0.25)
end

local function fire(entity)
    local p = GetPosition(entity)
    local bolt = InstantiatePrefab("Sandbox/ArenaWaveShooter/Prefabs/PlasmaBolt.prefab.json",
        p.x + facingX * 1.1, p.y, p.z + facingZ * 1.1)
    if bolt then SetForward(bolt, facingX, 0.0, facingZ) end
    PlaySound("Sandbox/ArenaWaveShooter/Audio/laser.wav", p, 0.6)
end

function OnUpdate(entity, dt)
    fireCooldown = math.max(0.0, fireCooldown - dt)
    dashCooldown = math.max(0.0, dashCooldown - dt)
    dashTime = math.max(0.0, dashTime - dt)
    hurtCooldown = math.max(0.0, hurtCooldown - dt)

    local ix, iz = 0.0, 0.0
    if IsKeyDown("W") or IsKeyDown("Up") then iz = iz - 1.0 end
    if IsKeyDown("S") or IsKeyDown("Down") then iz = iz + 1.0 end
    if IsKeyDown("A") or IsKeyDown("Left") then ix = ix - 1.0 end
    if IsKeyDown("D") or IsKeyDown("Right") then ix = ix + 1.0 end
    local rx, rz, padFire, padDash = GetRemoteMove()
    if math.abs(rx) > 0.12 or math.abs(rz) > 0.12 then ix, iz = rx, rz end

    local len = math.sqrt(ix * ix + iz * iz)
    if len > 0.01 then
        facingX, facingZ = ix / len, iz / len
        SetForward(entity, facingX, 0.0, facingZ)
    end

    if (IsKeyDown("LeftShift") or padDash) and dashCooldown <= 0.0 then
        dashCooldown, dashTime = DASH_DELAY, DASH_TIME
        SpawnParticles("Smoke", GetPosition(entity), 10)
    end

    local vy = GetLinearVelocity(entity).y -- keep gravity
    if dashTime > 0.0 then
        SetLinearVelocity(entity, facingX * DASH_SPEED, vy, facingZ * DASH_SPEED)
    elseif len > 0.01 then
        SetLinearVelocity(entity, facingX * MOVE_SPEED, vy, facingZ * MOVE_SPEED)
    else
        SetLinearVelocity(entity, 0.0, vy, 0.0)
    end

    if (IsKeyDown("Space") or IsMouseDown(0) or padFire) and fireCooldown <= 0.0 then
        fireCooldown = FIRE_DELAY
        fire(entity)
    end

    -- Fire TV strike: a shockwave around the hero
    if ConsumeFireTvStrike() then
        SpawnParticles("Fire", GetPosition(entity), 48)
        EmitNarrativeEvent("COMBAT_HIT", "protagonist", "antagonist", 0.45)
    end
end

function OnTriggerEnter(entity, other)
    if GetTag(other) ~= "Enemy" or hurtCooldown > 0.0 then return end
    hurtCooldown = 0.4
    hp = hp - 15
    print("Hero hit! HP: " .. math.max(hp, 0))
    PlaySound("Sandbox/ArenaWaveShooter/Audio/hit.wav", GetPosition(entity), 0.9)
    DestroyEntity(other)
    if hp <= 0 then
        print("Hero defeated - restarting the arena")
        LoadScene("Sandbox/ArenaWaveShooter/arena_wave_shooter.bge.json")
    end
end
