#pragma once
#include "../ECS/Scene.hpp"
#include "../Serialization/GLBAssetLoader.hpp"
#include "../World/TerrainSystem.hpp"
#include "../FX/ParticleSystem.hpp"
#include <cmath>
#include <glm/glm.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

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
    float ShadowMs = 0.0f;
    float SkyTerrainMs = 0.0f;
    float PBRPassMs = 0.0f;
    float ParticlePassMs = 0.0f;
    float PostFXMs = 0.0f;
    uint32_t DrawCalls = 0;
    uint32_t Triangles = 0;
    uint32_t ActiveParticles = 0;
};

class ViewportRenderer {
public:
    // Needs a current OpenGL 3.3 context with Platform::LoadGL() done, both here and in the destructor.
    ViewportRenderer();
    ~ViewportRenderer();
    ViewportRenderer(const ViewportRenderer&) = delete;
    ViewportRenderer& operator=(const ViewportRenderer&) = delete;

    void Resize(uint32_t width, uint32_t height);
    void UpdateCamera(float deltaTime, bool hovered, bool rightMouseDown, float mouseDeltaX, float mouseDeltaY,
                      bool forward, bool back, bool left, bool right, bool up, bool down);
    void Render(Scene& scene, float deltaTime = 0.0f, bool isPlaying = false, TerrainSystem* terrain = nullptr, ParticleSystem* particles = nullptr);
    void UploadMeshForEntity(uint32_t entityKey, const MeshData& data);
    const SkeletonData* GetEntitySkeleton(uint32_t entityKey) const { auto it = m_EntityMeshes.find(entityKey); return (it != m_EntityMeshes.end() && it->second->skeleton.HasSkin) ? &it->second->skeleton : nullptr; }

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
    struct GPUSubMesh {
        uint32_t offset = 0, count = 0, albedoTex = 0, normalTex = 0;
        glm::vec4 color{1.0f};
        float metallic = -1.0f, roughness = -1.0f; // negative: use the entity's material
    };
    struct GPUMesh {
        ~GPUMesh();
        uint32_t vao = 0, buffers[6] = {};
        std::vector<GPUSubMesh> parts;
        SkeletonData skeleton;
    };
    using MeshPtr = std::shared_ptr<GPUMesh>;

    static uint32_t CreateGLTexture(const EmbeddedTexture& tex);
    static MeshPtr CreateMesh(const MeshData& data);
    void LoadPendingMeshes(Scene& scene);
    void AdvanceAnimations(Scene& scene, float deltaTime, bool isPlaying);
    const GPUMesh& MeshFor(uint32_t entityKey, const std::string& assetPath) const;
    std::vector<glm::mat4> BonesFor(Scene& scene, entt::entity e, const GPUMesh& mesh) const;
    void RenderShadowMap(Scene& scene, const glm::vec3& toSun);
    void RenderPostProcess();
    void ReleaseTargets();

    static constexpr int kShadowSize = 2048;
    uint32_t m_HDRFBO = 0, m_HDRColorTex = 0, m_HDRDepthRBO = 0;
    uint32_t m_LdrFBO = 0, m_LdrTex = 0;
    uint32_t m_BloomFBO[2] = {}, m_BloomTex[2] = {};
    uint32_t m_PostFBO = 0, m_PostTex = 0;
    uint32_t m_ShadowFBO = 0, m_ShadowTex = 0;
    glm::mat4 m_LightVP{1.0f};
    uint32_t m_Width = 1280, m_Height = 720;
    uint32_t m_Shader = 0, m_ShadowShader = 0, m_SkyShader = 0, m_BrightShader = 0, m_BlurShader = 0, m_PostShader = 0, m_FxaaShader = 0;
    uint32_t m_TerrainShader = 0, m_FoliageShader = 0, m_ParticleShader = 0;
    MeshPtr m_Cube, m_Sphere, m_Capsule;
    uint32_t m_SkyVAO = 0, m_SkyVBO = 0, m_ParticleVAO = 0, m_ParticleVBO = 0;
    uint32_t m_TerrainVAO = 0, m_TerrainVBO = 0, m_TerrainEBO = 0, m_TerrainIndexCount = 0;
    uint32_t m_FoliageVAO = 0, m_BladeVBO = 0, m_FoliageInstanceVBO = 0, m_FoliageInstanceCount = 0;
    std::unordered_map<uint32_t, MeshPtr> m_EntityMeshes;
    std::unordered_map<std::string, std::weak_ptr<GPUMesh>> m_AssetMeshes; // shared between entities using the same file
    PostProcessSettings m_PostSettings;
    RenderFrameStats m_Stats;
    float m_Elapsed = 0.0f;
    uint32_t m_FrameIndex = 0;
    glm::vec3 m_CamPos{0.0f, 3.5f, 9.0f};
    float m_Yaw = -90.0f, m_Pitch = -18.0f;
};

} // namespace BGE
