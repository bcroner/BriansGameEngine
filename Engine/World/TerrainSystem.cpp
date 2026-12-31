#include "TerrainSystem.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <cstdlib>
#include <algorithm>

namespace BGE {

TerrainSystem::TerrainSystem(int gridRes, float worldSize)
    : m_Res(gridRes), m_Size(worldSize), m_Heights((gridRes + 1) * (gridRes + 1), 0.0f) {
    RebuildMesh();
}

void TerrainSystem::Sculpt(const glm::vec3& worldHit, float radius, float strength) {
    float half = m_Size * 0.5f;
    float step = m_Size / static_cast<float>(m_Res);
    bool changed = false;
    for (int z = 0; z <= m_Res; ++z) {
        for (int x = 0; x <= m_Res; ++x) {
            float wx = -half + x * step;
            float wz = -half + z * step;
            float d = glm::length(glm::vec2(wx - worldHit.x, wz - worldHit.z));
            if (d < radius) {
                float falloff = 0.5f * (1.0f + std::cos(3.1415926f * d / radius));
                m_Heights[z * (m_Res + 1) + x] += strength * falloff;
                changed = true;
            }
        }
    }
    if (changed) { RebuildMesh(); m_Dirty = true; }
}

void TerrainSystem::ScatterFoliage(int count, float minHeight) {
    float half = m_Size * 0.48f;
    for (int i = 0; i < count; ++i) {
        float rx = -half + (static_cast<float>(rand()) / RAND_MAX) * (half * 2.0f);
        float rz = -half + (static_cast<float>(rand()) / RAND_MAX) * (half * 2.0f);
        int gx = std::clamp(static_cast<int>((rx + m_Size * 0.5f) / m_Size * m_Res), 0, m_Res);
        int gz = std::clamp(static_cast<int>((rz + m_Size * 0.5f) / m_Size * m_Res), 0, m_Res);
        float h = m_Heights[gz * (m_Res + 1) + gx];
        if (h < minHeight) continue;
        float yaw = (static_cast<float>(rand()) / RAND_MAX) * 360.0f;
        float sc = 0.6f + (static_cast<float>(rand()) / RAND_MAX) * 0.9f;
        glm::mat4 m = glm::translate(glm::mat4(1.0f), {rx, h, rz})
                    * glm::rotate(glm::mat4(1.0f), glm::radians(yaw), {0, 1, 0})
                    * glm::scale(glm::mat4(1.0f), {sc, sc * 1.4f, sc});
        m_FoliageMatrices.push_back(m);
    }
    m_Dirty = true;
}

void TerrainSystem::Reset() {
    std::fill(m_Heights.begin(), m_Heights.end(), 0.0f);
    m_FoliageMatrices.clear();
    RebuildMesh();
    m_Dirty = true;
}

bool TerrainSystem::HasRelief() const {
    return std::any_of(m_Heights.begin(), m_Heights.end(), [](float h) { return std::abs(h) > 1e-4f; });
}

nlohmann::json TerrainSystem::ToJson() const {
    nlohmann::json foliage = nlohmann::json::array();
    for (const auto& m : m_FoliageMatrices) {
        nlohmann::json row = nlohmann::json::array();
        for (int c = 0; c < 4; ++c) for (int r = 0; r < 3; ++r) row.push_back(m[c][r]);
        foliage.push_back(std::move(row));
    }
    return {{"Resolution", m_Res}, {"Size", m_Size}, {"Heights", m_Heights}, {"Foliage", std::move(foliage)}};
}

void TerrainSystem::FromJson(const nlohmann::json& j) {
    if (!j.is_object()) return;
    const int res = j.value("Resolution", m_Res);
    const float size = j.value("Size", m_Size);
    if (res < 1 || res > 1024 || size <= 0.0f || !j.contains("Heights") || !j["Heights"].is_array()) return;
    const size_t expected = static_cast<size_t>(res + 1) * (res + 1);
    if (j["Heights"].size() != expected) return;

    m_Res = res;
    m_Size = size;
    m_Heights.clear();
    for (const auto& h : j["Heights"]) m_Heights.push_back(h.is_number() ? h.get<float>() : 0.0f);
    m_FoliageMatrices.clear();
    if (j.contains("Foliage") && j["Foliage"].is_array()) {
        for (const auto& row : j["Foliage"]) {
            if (!row.is_array() || row.size() != 12) continue;
            glm::mat4 m(1.0f);
            for (int c = 0; c < 4; ++c) for (int r = 0; r < 3; ++r) if (row[c * 3 + r].is_number()) m[c][r] = row[c * 3 + r].get<float>();
            m_FoliageMatrices.push_back(m);
        }
    }
    RebuildMesh();
    m_Dirty = true;
}

void TerrainSystem::RebuildMesh() {
    int stride = m_Res + 1;
    float half = m_Size * 0.5f;
    float step = m_Size / static_cast<float>(m_Res);
    m_Vertices.resize(stride * stride * 8);

    for (int z = 0; z < stride; ++z) {
        for (int x = 0; x < stride; ++x) {
            float hL = m_Heights[z * stride + std::max(0, x - 1)];
            float hR = m_Heights[z * stride + std::min(m_Res, x + 1)];
            float hD = m_Heights[std::max(0, z - 1) * stride + x];
            float hU = m_Heights[std::min(m_Res, z + 1) * stride + x];
            glm::vec3 n = glm::normalize(glm::vec3(hL - hR, 2.0f * step, hD - hU));
            size_t idx = (z * stride + x) * 8;
            m_Vertices[idx + 0] = -half + x * step;
            m_Vertices[idx + 1] = m_Heights[z * stride + x];
            m_Vertices[idx + 2] = -half + z * step;
            m_Vertices[idx + 3] = n.x; m_Vertices[idx + 4] = n.y; m_Vertices[idx + 5] = n.z;
            m_Vertices[idx + 6] = static_cast<float>(x) / m_Res * 8.0f;
            m_Vertices[idx + 7] = static_cast<float>(z) / m_Res * 8.0f;
        }
    }
    m_Indices.clear();
    for (int z = 0; z < m_Res; ++z) {
        for (int x = 0; x < m_Res; ++x) {
            uint32_t i0 = z * stride + x, i1 = i0 + 1, i2 = (z + 1) * stride + x, i3 = i2 + 1;
            m_Indices.insert(m_Indices.end(), {i0, i2, i1, i1, i2, i3});
        }
    }
}

} // namespace BGE
