#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace BGE {

struct EmbeddedTexture {
    int Width = 0, Height = 0, Channels = 4;
    std::vector<uint8_t> Pixels;
    bool Valid = false;
};

struct AnimKeyVec3 { float Time; glm::vec3 Value; };
struct AnimKeyQuat { float Time; glm::quat Value; };

struct JointChannel {
    int JointIndex = -1;
    std::vector<AnimKeyVec3> Translations;
    std::vector<AnimKeyQuat> Rotations;
    std::vector<AnimKeyVec3> Scales;
};

struct AnimationClipData {
    std::string Name;
    std::vector<JointChannel> Channels;
    float Duration = 0.0f;
};

struct SkeletonData {
    std::vector<int> JointNodes;
    std::vector<int> ParentJoints;
    std::vector<glm::mat4> InverseBindMatrices;
    std::vector<glm::vec3> RestTranslations;
    std::vector<glm::quat> RestRotations;
    std::vector<glm::vec3> RestScales;
    std::vector<JointChannel> Channels;
    std::vector<AnimationClipData> Clips;
    float Duration = 0.0f;
    bool HasSkin = false;

    int FindClipIndex(const std::string& clipName) const;
    std::vector<glm::vec3> EvaluateBoneGlobalPositions(float timeSec, int clipIndex = 0, int prevClipIndex = -1, float prevTimeSec = 0.0f, float blendAlpha = 1.0f) const;
    std::vector<glm::mat4> EvaluateBoneMatrices(float timeSec, int clipIndex = 0, int prevClipIndex = -1, float prevTimeSec = 0.0f, float blendAlpha = 1.0f) const;
};

// One material's range of the index buffer.
struct SubMeshData {
    uint32_t IndexOffset = 0, IndexCount = 0;
    glm::vec4 BaseColorFactor{1.0f};
    float MetallicFactor = 0.2f;
    float RoughnessFactor = 0.5f;
    EmbeddedTexture AlbedoTexture;
    EmbeddedTexture NormalTexture;
};

struct MeshData {
    std::vector<float> Positions;
    std::vector<float> Normals;
    std::vector<float> UVs;
    std::vector<uint16_t> Joints;
    std::vector<float> Weights;
    std::vector<uint32_t> Indices;
    glm::vec4 BaseColorFactor{1.0f};
    float MetallicFactor = 0.2f;
    float RoughnessFactor = 0.5f;
    EmbeddedTexture AlbedoTexture;
    EmbeddedTexture NormalTexture;
    // Filled only when a model has several materials; the fields above then hold neutral values.
    std::vector<SubMeshData> SubMeshes;
    SkeletonData Skeleton;
    bool Valid = false;
};

class GLBAssetLoader {
public:
    static MeshData LoadGLTFOrGLB(const std::string& filepath);
};

// Loads any supported model by extension (.glb, .gltf, .bdb). Valid is false on failure.
MeshData LoadMeshAsset(const std::string& filepath);

// Writes positions, normals, UVs, triangles and the base material (no textures, skin or submeshes).
bool SaveMeshAsGLB(const MeshData& mesh, const std::string& filepath);

} // namespace BGE
