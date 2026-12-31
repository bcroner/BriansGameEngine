#pragma once
#include "../ECS/Scene.hpp"
#include "../ECS/Components.hpp"
#include <vector>
#include <glm/glm.hpp>

namespace BGE {

struct ParticleVertex {
    glm::vec3 Position;
    glm::vec4 Color;
    float Size;
};

class ParticleSystem {
public:
    void Update(Scene& scene, float deltaTime);
    void Burst(ParticleEmitterComponent::Preset style, const glm::vec3& position, int count);
    const std::vector<ParticleVertex>& GetRenderVertices() const { return m_RenderVerts; }
    size_t GetActiveCount() const { return m_Particles.size(); }
    void Clear() { m_Particles.clear(); m_RenderVerts.clear(); }

private:
    struct Particle {
        glm::vec3 Pos, Vel;
        glm::vec4 StartCol, EndCol;
        float Age = 0.0f, MaxAge = 1.0f, Size = 16.0f, Gravity = 0.0f;
    };
    void Emit(ParticleEmitterComponent::Preset style, const glm::vec3& origin, float lifetime, float speed, float size);
    static constexpr size_t kMaxParticles = 4096;
    std::vector<Particle> m_Particles;
    std::vector<ParticleVertex> m_RenderVerts;
};

} // namespace BGE
