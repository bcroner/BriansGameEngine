#pragma once
#include "../ECS/Scene.hpp"
#include <vector>
#include <glm/glm.hpp>

namespace BGE {

class NavMeshSystem {
public:
    NavMeshSystem(int gridRes = 32, float worldSize = 32.0f);
    void BakeObstacles(Scene& scene);
    void UpdateAgents(Scene& scene, float deltaTime);
    int GetWalkableCellCount() const { return m_WalkableCount; }

private:
    std::vector<glm::vec3> FindPath(const glm::vec3& start, const glm::vec3& goal) const;
    int m_Res;
    float m_Size;
    std::vector<uint8_t> m_Blocked;
    int m_WalkableCount = 0;
};

} // namespace BGE
