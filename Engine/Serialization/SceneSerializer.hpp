#pragma once
#include "../ECS/Scene.hpp"
#include <string>

namespace BGE {

class SceneSerializer {
public:
    explicit SceneSerializer(Scene& scene) : m_Scene(scene) {}
    bool SerializeToJSON(const std::string& filepath);
    bool DeserializeFromJSON(const std::string& filepath);

private:
    Scene& m_Scene;
};

} // namespace BGE
