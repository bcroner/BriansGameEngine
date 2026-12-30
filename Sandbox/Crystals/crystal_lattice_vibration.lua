_CRYSTAL_STATE = _CRYSTAL_STATE or {}

local id = EntityId or 0
local st = _CRYSTAL_STATE[id]
if not st then
    st = {
        time = (id % 11) * 0.95,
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
    Transform.Rotation.y = (Transform.Rotation.y + 38.0 * dt) % 360.0
    Transform.Rotation.x = 18.0 * math.sin(t * 1.1)
    Transform.Position.y = st.base_y + 0.16 * math.sin(t * 2.2)
    local b = 1.0 + 0.045 * math.sin(t * 4.5)
    Transform.Scale.x, Transform.Scale.y, Transform.Scale.z = b, b, b
elseif string.find(name, "CdI2") then
    Transform.Rotation.y = (Transform.Rotation.y + 28.0 * dt) % 360.0
    Transform.Rotation.z = 12.0 * math.cos(t * 0.9)
    Transform.Position.y = st.base_y + 0.18 * math.sin(t * 1.9 + 1.0)
    local in_plane = 1.0 + 0.025 * math.sin(t * 3.8)
    local c_axis   = 1.0 + 0.075 * math.cos(t * 3.8)
    Transform.Scale.x, Transform.Scale.y, Transform.Scale.z = in_plane, c_axis, in_plane
elseif string.find(name, "HgCl2") then
    Transform.Rotation.y = (Transform.Rotation.y + 52.0 * dt) % 360.0
    Transform.Rotation.x = (Transform.Rotation.x + 22.0 * dt) % 360.0
    Transform.Position.y = st.base_y + 0.16 * math.sin(t * 2.6 + 2.1)
    local stretch = 0.065 * math.sin(t * 5.2)
    Transform.Scale.x = 1.0 + stretch
    Transform.Scale.y = 1.0 - 0.5 * stretch
    Transform.Scale.z = 1.0 - 0.5 * stretch
elseif string.find(name, "NaCl") then
    Transform.Rotation.y = (Transform.Rotation.y + 30.0 * dt) % 360.0
    Transform.Rotation.x = 14.0 * math.sin(t * 1.3)
    Transform.Position.y = st.base_y + 0.15 * math.sin(t * 2.0)
    local b = 1.0 + 0.05 * math.sin(t * 4.2)
    Transform.Scale.x, Transform.Scale.y, Transform.Scale.z = b, b, b
elseif string.find(name, "Diamond") then
    Transform.Rotation.y = (Transform.Rotation.y + 42.0 * dt) % 360.0
    Transform.Rotation.z = 16.0 * math.sin(t * 1.5)
    Transform.Position.y = st.base_y + 0.14 * math.sin(t * 2.5 + 0.7)
    local b = 1.0 + 0.03 * math.sin(t * 6.8)
    Transform.Scale.x, Transform.Scale.y, Transform.Scale.z = b, b, b
elseif string.find(name, "Ice_Ih") then
    Transform.Rotation.y = (Transform.Rotation.y + 24.0 * dt) % 360.0
    Transform.Rotation.x = 10.0 * math.cos(t * 1.0)
    Transform.Position.y = st.base_y + 0.18 * math.sin(t * 1.8 + 1.4)
    local a_ax = 1.0 + 0.04 * math.sin(t * 3.2)
    local c_ax = 1.0 + 0.055 * math.cos(t * 3.2)
    Transform.Scale.x, Transform.Scale.y, Transform.Scale.z = a_ax, c_ax, a_ax
elseif string.find(name, "Perovskite") then
    Transform.Rotation.y = (Transform.Rotation.y + 34.0 * dt) % 360.0
    Transform.Rotation.x = 15.0 * math.sin(t * 1.7)
    Transform.Rotation.z = 15.0 * math.cos(t * 1.7)
    Transform.Position.y = st.base_y + 0.16 * math.sin(t * 2.1 + 2.0)
    local b = 1.0 + 0.045 * math.sin(t * 4.0)
    Transform.Scale.x, Transform.Scale.y, Transform.Scale.z = b, b, b
else
    Transform.Rotation.y = (Transform.Rotation.y + 35.0 * dt) % 360.0
    Transform.Position.y = st.base_y + 0.15 * math.sin(t * 2.0)
    local b = 1.0 + 0.04 * math.sin(t * 4.0)
    Transform.Scale.x, Transform.Scale.y, Transform.Scale.z = b, b, b
end
