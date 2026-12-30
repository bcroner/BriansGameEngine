-- Creative Sci-Fi Fractal Orbit Showcase (Lua 5.4)
_FRACTAL_STATE = _FRACTAL_STATE or { t = 0.0, nodes = {} }

local dt = DeltaTime or 0.016
local id = EntityId or 0
local name = EntityName or ""

if string.find(name, "FractalCore") then
    _FRACTAL_STATE.t = _FRACTAL_STATE.t + dt
    local t = _FRACTAL_STATE.t
    local pulse = 1.15 + 0.12 * math.sin(t * 2.4)
    Transform.Scale.x, Transform.Scale.y, Transform.Scale.z = pulse, pulse, pulse
    Transform.Rotation.y = (Transform.Rotation.y + 25.0 * dt) % 360.0
    _FRACTAL_STATE.core = { x = Transform.Position.x, y = Transform.Position.y, z = Transform.Position.z }
    return
end

local t = _FRACTAL_STATE.t
local core = _FRACTAL_STATE.core or { x = 0.0, y = 2.6, z = 0.0 }

-- Tier 1: Macro-ring nodes (FractalRing_1..4)
local ringIdx = string.match(name, "FractalRing_(%d+)")
if ringIdx then
    local idx = tonumber(ringIdx) or 1
    local phase = (idx - 1) * (math.pi * 0.5) + t * 0.85
    local radius = 3.2
    local px = core.x + math.cos(phase) * radius
    local py = core.y + math.sin(t * 1.4 + idx) * 0.45
    local pz = core.z + math.sin(phase) * radius
    Transform.Position.x, Transform.Position.y, Transform.Position.z = px, py, pz
    Transform.Rotation.y = (Transform.Rotation.y + 60.0 * dt) % 360.0
    _FRACTAL_STATE.nodes[idx] = { x = px, y = py, z = pz }
    return
end

-- Tier 2: Micro-satellites orbiting each Tier-1 node (FractalSub_<parent>_<child>)
local pStr, cStr = string.match(name, "FractalSub_(%d+)_(%d+)")
if pStr and cStr then
    local pIdx = tonumber(pStr) or 1
    local cIdx = tonumber(cStr) or 1
    local parent = _FRACTAL_STATE.nodes[pIdx] or core
    local subPhase = (cIdx - 1) * math.pi + t * 3.1 + pIdx
    local subRadius = 0.95
    Transform.Position.x = parent.x + math.cos(subPhase) * subRadius
    Transform.Position.y = parent.y + math.cos(subPhase * 1.5) * 0.25
    Transform.Position.z = parent.z + math.sin(subPhase) * subRadius
    Transform.Rotation.x = (Transform.Rotation.x + 110.0 * dt) % 360.0
end
