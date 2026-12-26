#pragma once
#include "../ECS/Scene.hpp"
#include "../Serialization/GLBAssetLoader.hpp"
#include <glm/glm.hpp>
#include <cstdint>
#include <unordered_map>

namespace BGE {

class ViewportRenderer {
public:
    ViewportRenderer();
    ~ViewportRenderer();

    void Resize(uint32_t width, uint32_t height);
    void UpdateCamera(float deltaTime, bool hovered, bool rightMouseDown, float mouseDeltaX, float mouseDeltaY,
                      bool forward, bool back, bool left, bool right, bool up, bool down);
    void Render(Scene& scene);
    void UploadMeshForEntity(uint32_t entityKey, const MeshData& data);

    uint32_t GetColorAttachment() const { return m_ColorTex; }
    glm::mat4 GetViewMatrix() const;
    glm::mat4 GetProjectionMatrix() const;
    uint32_t GetWidth() const { return m_Width; }
    uint32_t GetHeight() const { return m_Height; }

private:
    struct GPUMesh {
        uint32_t vao = 0, vbo = 0, ebo = 0, indexCount = 0;
    };

    uint32_t m_FBO = 0, m_ColorTex = 0, m_DepthRBO = 0;
    uint32_t m_Width = 1280, m_Height = 720;
    uint32_t m_Shader = 0, m_GridShader = 0;
    GPUMesh m_CubeMesh;
    uint32_t m_GridVAO = 0;
    std::unordered_map<uint32_t, GPUMesh> m_EntityMeshes;

    glm::vec3 m_CamPos{0.0f, 3.0f, 8.0f};
    float m_Yaw = -90.0f, m_Pitch = -18.0f;
};

} // namespace BGE
