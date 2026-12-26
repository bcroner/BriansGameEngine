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
    void Render(Scene& scene, float deltaTime = 0.0f, bool isPlaying = false);
    void UploadMeshForEntity(uint32_t entityKey, const MeshData& data);

    uint32_t GetColorAttachment() const { return m_ColorTex; }
    uint32_t GetFramebufferID() const { return m_FBO; }
    glm::vec3 GetCameraPosition() const { return m_CamPos; }
    glm::vec3 GetCameraForward() const;
    glm::mat4 GetViewMatrix() const;
    glm::mat4 GetProjectionMatrix() const;

private:
    struct GPUMesh {
        uint32_t vao = 0, vboPos = 0, vboNorm = 0, vboUV = 0, vboJoints = 0, vboWeights = 0, ebo = 0;
        uint32_t indexCount = 0, albedoTex = 0, normalTex = 0;
        bool hasAlbedo = false, hasNormal = false;
        SkeletonData skeleton;
    };

    uint32_t CreateGLTexture(const EmbeddedTexture& tex);
    uint32_t m_FBO = 0, m_ColorTex = 0, m_DepthRBO = 0;
    uint32_t m_ShadowFBO = 0, m_ShadowDepthTex = 0;
    uint32_t m_Width = 1280, m_Height = 720;
    uint32_t m_Shader = 0, m_GridShader = 0, m_ShadowShader = 0, m_SkyShader = 0;
    GPUMesh m_CubeMesh;
    uint32_t m_GridVAO = 0, m_SkyVAO = 0;
    std::unordered_map<uint32_t, GPUMesh> m_EntityMeshes;
    glm::vec3 m_CamPos{0.0f, 3.0f, 8.0f};
    float m_Yaw = -90.0f, m_Pitch = -18.0f;
};

} // namespace BGE
