#pragma once
#include "../ECS/Scene.hpp"
#include <glm/glm.hpp>
#include <memory>
#include <vector>

namespace BGE {

class TerrainSystem;

struct ContactEvent {
    entt::entity A = entt::null;
    entt::entity B = entt::null;
};

class PhysicsWorld {
public:
    PhysicsWorld();
    ~PhysicsWorld();

    // Pass the terrain to make sculpted ground solid.
    void OnPlayStart(Scene& scene, const TerrainSystem* terrain = nullptr);
    void Step(Scene& scene, float deltaTime);
    void OnPlayStop(Scene& scene);

    // These need a RigidBodyComponent. They work from the frame the component is added and return
    // false when the entity has no body.
    bool SetLinearVelocity(Scene& scene, entt::entity e, const glm::vec3& velocity);
    bool ApplyImpulse(Scene& scene, entt::entity e, const glm::vec3& impulse);
    glm::vec3 GetLinearVelocity(Scene& scene, entt::entity e) const;

    // Pairs that started touching since the last call.
    std::vector<ContactEvent> TakeContacts();
    size_t GetBodyCount() const;

private:
    void SyncBodies(Scene& scene);
    struct Impl;
    std::unique_ptr<Impl> m_Impl;
};

} // namespace BGE
