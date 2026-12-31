#pragma once
#include <vector>
#include <cstdint>
#include <glm/glm.hpp>
#include <nlohmann/json.hpp>

namespace BGE {

class TerrainSystem {
public:
    TerrainSystem(int gridRes = 64, float worldSize = 40.0f);

    void Sculpt(const glm::vec3& worldHit, float radius, float strength);
    void ScatterFoliage(int count, float minHeight = -0.2f);
    void ClearFoliage() { m_FoliageMatrices.clear(); m_Dirty = true; }
    void Reset();

    bool HasRelief() const;   // any height differs from flat ground
    bool HasContent() const { return HasRelief() || !m_FoliageMatrices.empty(); }
    nlohmann::json ToJson() const;
    void FromJson(const nlohmann::json& j);

    const std::vector<float>& GetVertices() const { return m_Vertices; }
    const std::vector<uint32_t>& GetIndices() const { return m_Indices; }
    const std::vector<glm::mat4>& GetFoliageMatrices() const { return m_FoliageMatrices; }
    bool IsDirty() const { return m_Dirty; }
    void ClearDirty() { m_Dirty = false; }

private:
    void RebuildMesh();
    int m_Res;
    float m_Size;
    std::vector<float> m_Heights;
    std::vector<float> m_Vertices; // pos(3) + norm(3) + uv(2)
    std::vector<uint32_t> m_Indices;
    std::vector<glm::mat4> m_FoliageMatrices;
    bool m_Dirty = true;
};

} // namespace BGE
