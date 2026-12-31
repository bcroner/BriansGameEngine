#include "NavMeshSystem.hpp"
#include "../ECS/Components.hpp"
#include <queue>
#include <cmath>
#include <algorithm>

namespace BGE {

namespace {
struct GridNode {
    float f;
    int idx;
    bool operator>(const GridNode& o) const { return f > o.f; }
};

struct AgentPos {
    entt::entity e;
    glm::vec3 pos;
};
} // namespace

NavMeshSystem::NavMeshSystem(int gridRes, float worldSize)
    : m_Res(gridRes), m_Size(worldSize), m_Blocked(gridRes * gridRes, 0), m_WalkableCount(gridRes * gridRes) {}

void NavMeshSystem::BakeObstacles(Scene& scene) {
    std::fill(m_Blocked.begin(), m_Blocked.end(), 0);
    float half = m_Size * 0.5f;
    float cell = m_Size / static_cast<float>(m_Res);
    std::lock_guard lock(scene.Mutex());
    auto view = scene.Registry().view<TransformComponent, RigidBodyComponent>();
    for (auto e : view) {
        const auto& tc = view.get<TransformComponent>(e);
        const auto& rb = view.get<RigidBodyComponent>(e);
        if (rb.Type != RigidBodyComponent::BodyType::Static || rb.IsSensor) continue;
        // World-space footprint of the (possibly rotated) box. Floors end at or below ankle height.
        const glm::mat3 rot(tc.GetRotationMatrix());
        glm::vec3 ext(0.0f);
        for (int r = 0; r < 3; ++r) for (int c = 0; c < 3; ++c) ext[r] += std::abs(rot[c][r]) * rb.BoxHalfExtents[c];
        if (tc.Position.y + ext.y < 0.3f || tc.Position.y - ext.y > 2.0f) continue;
        for (int z = 0; z < m_Res; ++z) {
            for (int x = 0; x < m_Res; ++x) {
                float wx = -half + (x + 0.5f) * cell;
                float wz = -half + (z + 0.5f) * cell;
                if (std::abs(wx - tc.Position.x) <= ext.x + 0.4f &&
                    std::abs(wz - tc.Position.z) <= ext.z + 0.4f) {
                    m_Blocked[z * m_Res + x] = 1;
                }
            }
        }
    }
    m_WalkableCount = 0;
    for (uint8_t b : m_Blocked) if (!b) m_WalkableCount++;
}

std::vector<glm::vec3> NavMeshSystem::FindPath(const glm::vec3& start, const glm::vec3& goal) const {
    float half = m_Size * 0.5f;
    float cell = m_Size / static_cast<float>(m_Res);
    int sx = std::clamp(static_cast<int>((start.x + half) / cell), 0, m_Res - 1);
    int sz = std::clamp(static_cast<int>((start.z + half) / cell), 0, m_Res - 1);
    int gx = std::clamp(static_cast<int>((goal.x + half) / cell), 0, m_Res - 1);
    int gz = std::clamp(static_cast<int>((goal.z + half) / cell), 0, m_Res - 1);
    int sIdx = sz * m_Res + sx;
    int gIdx = gz * m_Res + gx;

    std::vector<int> parent(m_Res * m_Res, -1);
    std::vector<float> gScore(m_Res * m_Res, 1e9f);
    std::priority_queue<GridNode, std::vector<GridNode>, std::greater<GridNode>> open;
    gScore[sIdx] = 0.0f;
    open.push({0.0f, sIdx});

    const int dirs[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
    while (!open.empty()) {
        auto [f, cur] = open.top(); open.pop();
        if (cur == gIdx) break;
        int cx = cur % m_Res, cz = cur / m_Res;
        for (auto& d : dirs) {
            int nx = cx + d[0], nz = cz + d[1];
            if (nx < 0 || nz < 0 || nx >= m_Res || nz >= m_Res) continue;
            int nIdx = nz * m_Res + nx;
            if (m_Blocked[nIdx] && nIdx != gIdx) continue;
            float ng = gScore[cur] + 1.0f;
            if (ng < gScore[nIdx]) {
                gScore[nIdx] = ng; parent[nIdx] = cur;
                float h = static_cast<float>(std::abs(nx - gx) + std::abs(nz - gz));
                open.push({ng + h, nIdx});
            }
        }
    }

    std::vector<glm::vec3> path;
    if (parent[gIdx] == -1 && sIdx != gIdx) return path; // unreachable
    for (int at = gIdx; at != -1 && at != sIdx; at = parent[at]) {
        int px = at % m_Res, pz = at / m_Res;
        path.push_back({-half + (px + 0.5f) * cell, goal.y, -half + (pz + 0.5f) * cell});
    }
    std::reverse(path.begin(), path.end());
    return path;
}

void NavMeshSystem::UpdateAgents(Scene& scene, float dt) {
    if (dt <= 0.0f) return;
    static const glm::vec3 waypoints[4] = {{4.5f, 0.5f, 4.5f}, {-4.5f, 0.5f, 4.5f}, {-4.5f, 0.5f, -4.5f}, {4.5f, 0.5f, -4.5f}};
    std::lock_guard lock(scene.Mutex());
    auto view = scene.Registry().view<TransformComponent, NavAgentComponent>();

    std::vector<AgentPos> positions;
    for (auto e : view) positions.push_back({e, view.get<TransformComponent>(e).Position});

    for (auto e : view) {
        auto& tc = view.get<TransformComponent>(e);
        auto& nav = view.get<NavAgentComponent>(e);
        glm::vec3 prevPos = tc.Position;

        if (nav.AutoPatrol) {
            nav.Target = waypoints[nav.WaypointIndex % 4];
            if (glm::length(glm::vec2(nav.Target.x - tc.Position.x, nav.Target.z - tc.Position.z)) < 0.6f)
                nav.WaypointIndex = (nav.WaypointIndex + 1) % 4;
        }
        auto path = FindPath(tc.Position, nav.Target);
        const bool sameCell = path.empty() && glm::length(glm::vec2(nav.Target.x - tc.Position.x, nav.Target.z - tc.Position.z)) < 2.0f * m_Size / m_Res;
        // No route: stay put (crowd separation still applies) instead of walking through walls.
        glm::vec3 nextPt = !path.empty() ? path.front() : sameCell ? nav.Target : tc.Position;
        if (path.size() == 1) nextPt = nav.Target;
        glm::vec3 dir = nextPt - tc.Position; dir.y = 0.0f;
        float distToGoal = glm::length(glm::vec2(nav.Target.x - tc.Position.x, nav.Target.z - tc.Position.z));
        dir = glm::length(dir) > 0.05f ? glm::normalize(dir) : glm::vec3(0.0f);

        glm::vec3 sep(0.0f);
        for (const auto& other : positions) {
            if (other.e == e) continue;
            glm::vec3 diff = tc.Position - other.pos; diff.y = 0.0f;
            float d = glm::length(diff);
            if (d > 0.001f && d < nav.AvoidanceRadius) sep += (diff / d) * ((nav.AvoidanceRadius - d) / nav.AvoidanceRadius);
        }
        glm::vec3 move = dir + sep * 1.4f;
        if (glm::length(move) > 0.001f && (nav.AutoPatrol || distToGoal > 0.15f)) {
            move = glm::normalize(move);
            tc.Position += move * nav.MoveSpeed * dt;
            tc.Rotation.y = glm::degrees(std::atan2(move.x, move.z));
        }

        if (scene.Registry().all_of<AnimatorComponent>(e)) {
            auto& an = scene.Registry().get<AnimatorComponent>(e);
            float planarSpeed = glm::length(glm::vec2(tc.Position.x - prevPos.x, tc.Position.z - prevPos.z)) / dt;
            bool isMoving = planarSpeed > 0.15f;
            const char* desiredClip = isMoving ? "Walk" : "Idle";
            if (an.ActiveClip != desiredClip) {
                an.ActiveClip = desiredClip; // the renderer resolves the clip and cross-fades to it
                an.BlendDuration = 0.25f;
                an.Playing = true;
            }
            an.PlaybackSpeed = isMoving ? std::clamp(planarSpeed / 2.5f, 0.5f, 2.2f) : 1.0f;
        }
    }
}

} // namespace BGE
