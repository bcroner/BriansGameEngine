#include "ParticleSystem.hpp"
#include "../ECS/Components.hpp"
#include <cstdlib>
#include <algorithm>

namespace BGE {

static float RandF(float lo, float hi) {
    return lo + (static_cast<float>(rand()) / RAND_MAX) * (hi - lo);
}

void ParticleSystem::Emit(ParticleEmitterComponent::Preset style, const glm::vec3& origin, float lifetime, float speed, float size) {
    if (m_Particles.size() >= kMaxParticles) return;
    Particle p;
    p.Pos = origin + glm::vec3(RandF(-0.15f, 0.15f), 0.0f, RandF(-0.15f, 0.15f));
    p.MaxAge = std::max(0.01f, lifetime * RandF(0.75f, 1.25f));
    p.Size = size * RandF(0.8f, 1.2f);
    if (style == ParticleEmitterComponent::Preset::Fire) {
        p.Vel = glm::vec3(RandF(-0.4f, 0.4f), speed * RandF(0.8f, 1.3f), RandF(-0.4f, 0.4f));
        p.StartCol = {1.8f, 0.85f, 0.2f, 1.0f}; p.EndCol = {0.8f, 0.1f, 0.02f, 0.0f}; p.Gravity = 0.4f;
    } else if (style == ParticleEmitterComponent::Preset::Smoke) {
        p.Vel = glm::vec3(RandF(-0.3f, 0.3f), speed * 0.6f, RandF(-0.3f, 0.3f));
        p.StartCol = {0.45f, 0.46f, 0.48f, 0.65f}; p.EndCol = {0.2f, 0.2f, 0.22f, 0.0f}; p.Gravity = 0.15f;
    } else {
        p.Vel = glm::vec3(RandF(-2.5f, 2.5f), speed * RandF(0.8f, 1.6f), RandF(-2.5f, 2.5f));
        p.StartCol = {2.2f, 1.7f, 0.5f, 1.0f}; p.EndCol = {1.2f, 0.3f, 0.05f, 0.0f}; p.Gravity = -9.8f;
    }
    m_Particles.push_back(p);
}

void ParticleSystem::Burst(ParticleEmitterComponent::Preset style, const glm::vec3& position, int count) {
    for (int i = 0; i < std::min(count, 512); ++i) Emit(style, position, 0.8f, 3.0f, 14.0f);
}

void ParticleSystem::Update(Scene& scene, float dt) {
    if (dt <= 0.0f) return;
    std::lock_guard lock(scene.Mutex());
    auto view = scene.Registry().view<TransformComponent, ParticleEmitterComponent>();
    for (auto e : view) {
        const auto& tc = view.get<TransformComponent>(e);
        auto& em = view.get<ParticleEmitterComponent>(e);
        if (!em.Active) continue;
        em.Accumulator = std::min(em.Accumulator + em.EmitRate * dt, 256.0f);
        const int toSpawn = static_cast<int>(em.Accumulator);
        em.Accumulator -= static_cast<float>(toSpawn);
        for (int i = 0; i < toSpawn; ++i) Emit(em.Style, tc.Position, em.Lifetime, em.Speed, em.PointSize);
    }

    m_RenderVerts.clear();
    m_RenderVerts.reserve(m_Particles.size());
    for (size_t i = 0; i < m_Particles.size();) {
        auto& p = m_Particles[i];
        p.Age += dt;
        if (p.Age >= p.MaxAge) {
            m_Particles[i] = m_Particles.back();
            m_Particles.pop_back();
            continue;
        }
        p.Vel.y += p.Gravity * dt;
        p.Pos += p.Vel * dt;
        float t = p.Age / p.MaxAge;
        m_RenderVerts.push_back({p.Pos, glm::mix(p.StartCol, p.EndCol, t), p.Size * (1.0f - t * 0.35f)});
        ++i;
    }
}

} // namespace BGE
