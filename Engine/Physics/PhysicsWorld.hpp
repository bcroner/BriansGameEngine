#pragma once
#include "../ECS/Scene.hpp"
#include <memory>

namespace BGE {

class PhysicsWorld {
public:
    PhysicsWorld();
    ~PhysicsWorld();

    void OnPlayStart(Scene& scene);
    void Step(Scene& scene, float deltaTime);
    void OnPlayStop(Scene& scene);

private:
    struct Impl;
    std::unique_ptr<Impl> m_Impl;
};

} // namespace BGE
