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
