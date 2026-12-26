#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

namespace BGE {

struct TagComponent { std::string Tag = "Entity"; };

struct TransformComponent {
    glm::vec3 Position{0.0f, 0.0f, 0.0f};
    glm::vec3 Rotation{0.0f, 0.0f, 0.0f};
    glm::vec3 Scale{1.0f, 1.0f, 1.0f};

    glm::mat4 GetTransform() const {
        glm::mat4 rot = glm::rotate(glm::mat4(1.0f), glm::radians(Rotation.x), {1, 0, 0})
                      * glm::rotate(glm::mat4(1.0f), glm::radians(Rotation.y), {0, 1, 0})
                      * glm::rotate(glm::mat4(1.0f), glm::radians(Rotation.z), {0, 0, 1});
        return glm::translate(glm::mat4(1.0f), Position) * rot * glm::scale(glm::mat4(1.0f), Scale);
    }
};

struct MeshRendererComponent {
    std::string AssetPath;
    glm::vec4 BaseColor{0.85f, 0.85f, 0.90f, 1.0f};
    float Metallic = 0.2f;
    float Roughness = 0.5f;
    uint32_t VertexCount = 0;
    uint32_t IndexCount = 0;
    bool Loaded = false;
    bool HasAlbedoTex = false;
    bool HasNormalTex = false;
};

struct RigidBodyComponent {
    enum class BodyType { Static = 0, Dynamic = 1 };
    BodyType Type = BodyType::Dynamic;
    glm::vec3 BoxHalfExtents{0.5f, 0.5f, 0.5f};
    float Mass = 1.0f;
    uint32_t JoltBodyID = 0xFFFFFFFF;
    bool Initialized = false;
};

struct ScriptComponent {
    std::string ScriptPath;
    bool Active = true;
};

struct CSharpScriptComponent {
    std::string AssemblyPath;
    std::string ClassName = "GameScripts.PlayerController";
    bool Active = true;
};

} // namespace BGE
