-- Lua 5.4 Group 12 Crystal Unit-Cell Rotation & Optical Phonon Vibration Script
_CRYSTAL_STATE = _CRYSTAL_STATE or {}

local id = EntityId or 0
local st = _CRYSTAL_STATE[id]
if not st then
    st = {
        time = (id % 7) * 1.15,
        base_x = Transform.Position.x,
        base_y = Transform.Position.y,
        base_z = Transform.Position.z
    }
    _CRYSTAL_STATE[id] = st
end

local dt = DeltaTime or 0.016
st.time = st.time + dt
local t = st.time
local name = EntityName or ""

if string.find(name, "ZnCl2") then
    -- 3D corner-sharing tetrahedral network: steady precession + isotropic breathing
    Transform.Rotation.y = (Transform.Rotation.y + 38.0 * dt) % 360.0
    Transform.Rotation.x = 18.0 * math.sin(t * 1.1)
    Transform.Position.y = st.base_y + 0.16 * math.sin(t * 2.2)
    local b = 1.0 + 0.045 * math.sin(t * 4.5)
    Transform.Scale.x = b
    Transform.Scale.y = b
    Transform.Scale.z = b
elseif string.find(name, "CdI2") then
    -- 2D layered van der Waals sheets: basal rotation + c-axis interlayer breathing
    Transform.Rotation.y = (Transform.Rotation.y + 28.0 * dt) % 360.0
    Transform.Rotation.z = 12.0 * math.cos(t * 0.9)
    Transform.Position.y = st.base_y + 0.18 * math.sin(t * 1.9 + 1.0)
    local in_plane = 1.0 + 0.025 * math.sin(t * 3.8)
    local c_axis   = 1.0 + 0.075 * math.cos(t * 3.8)
    Transform.Scale.x = in_plane
    Transform.Scale.y = c_axis
    Transform.Scale.z = in_plane
elseif string.find(name, "HgCl2") then
    -- Linear molecular solid: fast molecular tumbling + symmetric axial stretch
    Transform.Rotation.y = (Transform.Rotation.y + 52.0 * dt) % 360.0
    Transform.Rotation.x = (Transform.Rotation.x + 22.0 * dt) % 360.0
    Transform.Position.y = st.base_y + 0.16 * math.sin(t * 2.6 + 2.1)
    local stretch = 0.065 * math.sin(t * 5.2)
    Transform.Scale.x = 1.0 + stretch
    Transform.Scale.y = 1.0 - 0.5 * stretch
    Transform.Scale.z = 1.0 - 0.5 * stretch
else
    -- Default BDB1 crystal manifold animation
    Transform.Rotation.y = (Transform.Rotation.y + 35.0 * dt) % 360.0
    Transform.Position.y = st.base_y + 0.15 * math.sin(t * 2.0)
    local b = 1.0 + 0.04 * math.sin(t * 4.0)
    Transform.Scale.x = b
    Transform.Scale.y = b
    Transform.Scale.z = b
end
