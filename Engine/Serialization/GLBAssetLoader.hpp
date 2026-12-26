#pragma once
#include <string>
#include <vector>
#include <cstdint>

namespace BGE {

struct MeshData {
    std::vector<float> Positions;
    std::vector<float> Normals;
    std::vector<uint32_t> Indices;
    bool Valid = false;
};

class GLBAssetLoader {
public:
    static MeshData LoadGLTFOrGLB(const std::string& filepath);
};

} // namespace BGE
