#pragma once
#include "../ECS/Scene.hpp"
#include "../Serialization/GLBAssetLoader.hpp"
#include "../World/TerrainSystem.hpp"
#include "../FX/ParticleSystem.hpp"
#include <cmath>
#include <glm/glm.hpp>
#include <cstdint>
#include <unordered_map>

namespace BGE {

struct PostProcessSettings {
    bool EnableBloom = true;
    bool EnableACES = true;
    bool EnableFXAA = true;
    float Exposure = 1.15f;
    float BloomThreshold = 1.0f;
    float BloomIntensity = 0.45f;
};

struct RenderFrameStats {
    float SkyTerrainMs = 0.0f;
    float PBRPassMs = 0.0f;
    float ParticlePassMs = 0.0f;
    float PostFXMs = 0.0f;
    uint32_t DrawCalls = 0;
    uint32_t ActiveParticles = 0;
};

class ViewportRenderer {
public:
    ViewportRenderer();
    ~ViewportRenderer();

    void Resize(uint32_t width, uint32_t height);
    void UpdateCamera(float deltaTime, bool hovered, bool rightMouseDown, float mouseDeltaX, float mouseDeltaY,
                      bool forward, bool back, bool left, bool right, bool up, bool down);
    void Render(Scene& scene, float deltaTime = 0.0f, bool isPlaying = false, TerrainSystem* terrain = nullptr, ParticleSystem* particles = nullptr);
    void UploadMeshForEntity(uint32_t entityKey, const MeshData& data);
    bool HasMeshForEntity(uint32_t entityKey) const { return m_EntityMeshes.contains(entityKey); }
    const SkeletonData* GetEntitySkeleton(uint32_t entityKey) const { auto it = m_EntityMeshes.find(entityKey); return (it != m_EntityMeshes.end() && it->second.skeleton.HasSkin) ? &it->second.skeleton : nullptr; }

    PostProcessSettings& PostProcess() { return m_PostSettings; }
    const RenderFrameStats& GetStats() const { return m_Stats; }
    uint32_t GetColorAttachment() const { return m_PostTex; }
    uint32_t GetFramebufferID() const { return m_PostFBO; }
    glm::vec3 GetCameraPosition() const { return m_CamPos; }
    void SetCameraPose(const glm::vec3& pos, const glm::vec3& target) {
        m_CamPos = pos;
        glm::vec3 d = target - pos;
        if (glm::length(d) > 0.001f) {
            d = glm::normalize(d);
            m_Yaw = glm::degrees(std::atan2(d.z, d.x));
            m_Pitch = glm::degrees(std::asin(glm::clamp(d.y, -0.99f, 0.99f)));
        }
    }
    glm::vec3 GetCameraForward() const;
    glm::mat4 GetViewMatrix() const;
    glm::mat4 GetProjectionMatrix() const;

private:
    struct GPUMesh {
        uint32_t vao = 0, vboPos = 0, vboNorm = 0, vboUV = 0, vboJoints = 0, vboWeights = 0, ebo = 0;
        uint32_t indexCount = 0, albedoTex = 0, normalTex = 0;
        bool hasAlbedo = false, hasNormal = false;
        SkeletonData skeleton;
        struct Part { uint32_t indexOffset, indexCount, albedoTex; glm::vec4 color; float metallic, roughness; };
        std::vector<Part> parts;
    };

    uint32_t CreateGLTexture(const EmbeddedTexture& tex);
    uint32_t m_HDRFBO = 0, m_HDRColorTex = 0, m_HDRDepthRBO = 0;
    uint32_t m_PostFBO = 0, m_PostTex = 0;
    uint32_t m_Width = 1280, m_Height = 720;
    uint32_t m_Shader = 0, m_SkyShader = 0, m_PostShader = 0, m_TerrainShader = 0, m_FoliageShader = 0, m_ParticleShader = 0;
    GPUMesh m_CubeMesh;
    uint32_t m_SkyVAO = 0, m_ParticleVAO = 0, m_ParticleVBO = 0;
    uint32_t m_TerrainVAO = 0, m_TerrainVBO = 0, m_TerrainEBO = 0, m_TerrainIndexCount = 0;
    uint32_t m_FoliageVAO = 0, m_FoliageInstanceVBO = 0, m_FoliageInstanceCount = 0;
    std::unordered_map<uint32_t, GPUMesh> m_EntityMeshes;
    PostProcessSettings m_PostSettings;
    RenderFrameStats m_Stats;
    glm::vec3 m_CamPos{0.0f, 3.5f, 9.0f};
    float m_Yaw = -90.0f, m_Pitch = -18.0f;
};

} // namespace BGE
