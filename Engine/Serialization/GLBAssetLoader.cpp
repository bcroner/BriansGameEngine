#define TINYGLTF_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <tiny_gltf.h>
#include "GLBAssetLoader.hpp"

namespace BGE {

static EmbeddedTexture ExtractImage(const tinygltf::Model& model, int texIndex) {
    EmbeddedTexture out;
    if (texIndex < 0 || texIndex >= static_cast<int>(model.textures.size())) return out;
    int src = model.textures[texIndex].source;
    if (src < 0 || src >= static_cast<int>(model.images.size())) return out;
    const auto& img = model.images[src];
    if (img.image.empty() || img.width <= 0 || img.height <= 0) return out;
    out.Width = img.width; out.Height = img.height; out.Channels = img.component; out.Pixels = img.image; out.Valid = true;
    return out;
}

MeshData GLBAssetLoader::LoadGLTFOrGLB(const std::string& filepath) {
    MeshData result;
    tinygltf::Model model; tinygltf::TinyGLTF loader; std::string err, warn;
    bool isBin = filepath.ends_with(".glb") || filepath.ends_with(".GLB");
    bool ret = isBin ? loader.LoadBinaryFromFile(&model, &err, &warn, filepath)
                     : loader.LoadASCIIFromFile(&model, &err, &warn, filepath);
    if (!ret || model.meshes.empty()) return result;

    const auto& prim = model.meshes[0].primitives[0];
    if (prim.attributes.contains("POSITION")) {
        const auto& acc = model.accessors[prim.attributes.at("POSITION")];
        const auto& bv = model.bufferViews[acc.bufferView];
        const float* p = reinterpret_cast<const float*>(&model.buffers[bv.buffer].data[bv.byteOffset + acc.byteOffset]);
        result.Positions.assign(p, p + acc.count * 3);
    }
    if (prim.attributes.contains("NORMAL")) {
        const auto& acc = model.accessors[prim.attributes.at("NORMAL")];
        const auto& bv = model.bufferViews[acc.bufferView];
        const float* n = reinterpret_cast<const float*>(&model.buffers[bv.buffer].data[bv.byteOffset + acc.byteOffset]);
        result.Normals.assign(n, n + acc.count * 3);
    } else {
        result.Normals.resize(result.Positions.size(), 0.0f);
        for (size_t i = 1; i < result.Normals.size(); i += 3) result.Normals[i] = 1.0f;
    }
    if (prim.attributes.contains("TEXCOORD_0")) {
        const auto& acc = model.accessors[prim.attributes.at("TEXCOORD_0")];
        const auto& bv = model.bufferViews[acc.bufferView];
        const float* uv = reinterpret_cast<const float*>(&model.buffers[bv.buffer].data[bv.byteOffset + acc.byteOffset]);
        result.UVs.assign(uv, uv + acc.count * 2);
    } else {
        result.UVs.resize((result.Positions.size() / 3) * 2, 0.0f);
    }
    if (prim.indices >= 0) {
        const auto& acc = model.accessors[prim.indices];
        const auto& bv = model.bufferViews[acc.bufferView];
        const uint8_t* raw = &model.buffers[bv.buffer].data[bv.byteOffset + acc.byteOffset];
        for (size_t i = 0; i < acc.count; ++i) {
            if (acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) result.Indices.push_back(reinterpret_cast<const uint16_t*>(raw)[i]);
            else if (acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) result.Indices.push_back(reinterpret_cast<const uint32_t*>(raw)[i]);
        }
    }
    if (prim.material >= 0 && prim.material < static_cast<int>(model.materials.size())) {
        const auto& mat = model.materials[prim.material];
        const auto& pbr = mat.pbrMetallicRoughness;
        if (pbr.baseColorFactor.size() == 4)
            result.BaseColorFactor = {pbr.baseColorFactor[0], pbr.baseColorFactor[1], pbr.baseColorFactor[2], pbr.baseColorFactor[3]};
        result.MetallicFactor = static_cast<float>(pbr.metallicFactor);
        result.RoughnessFactor = static_cast<float>(pbr.roughnessFactor);
        result.AlbedoTexture = ExtractImage(model, pbr.baseColorTexture.index);
        result.NormalTexture = ExtractImage(model, mat.normalTexture.index);
    }
    result.Valid = !result.Positions.empty();
    return result;
}

} // namespace BGE
