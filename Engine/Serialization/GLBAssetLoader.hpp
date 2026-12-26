#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <glm/glm.hpp>

namespace BGE {

struct EmbeddedTexture {
    int Width = 0, Height = 0, Channels = 4;
    std::vector<uint8_t> Pixels;
    bool Valid = false;
};

struct MeshData {
    std::vector<float> Positions;
    std::vector<float> Normals;
    std::vector<float> UVs;
    std::vector<uint32_t> Indices;
    glm::vec4 BaseColorFactor{1.0f};
    float MetallicFactor = 0.2f;
    float RoughnessFactor = 0.5f;
    EmbeddedTexture AlbedoTexture;
    EmbeddedTexture NormalTexture;
    bool Valid = false;
};

class GLBAssetLoader {
public:
    static MeshData LoadGLTFOrGLB(const std::string& filepath);
};

} // namespace BGE
