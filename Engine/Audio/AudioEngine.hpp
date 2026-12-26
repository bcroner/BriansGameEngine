#pragma once
#include "../ECS/Scene.hpp"
#include <glm/glm.hpp>
#include <memory>

namespace BGE {

class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();

    void OnPlayStart(Scene& scene);
    void Update(Scene& scene, const glm::vec3& listenerPos, const glm::vec3& listenerForward);
    void OnPlayStop(Scene& scene);

private:
    struct Impl;
    std::unique_ptr<Impl> m_Impl;
};

} // namespace BGE
