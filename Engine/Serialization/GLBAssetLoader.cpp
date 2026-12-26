#define TINYGLTF_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <tiny_gltf.h>
#include "GLBAssetLoader.hpp"
#include <iostream>

namespace BGE {

MeshData GLBAssetLoader::LoadGLTFOrGLB(const std::string& filepath) {
    MeshData result;
    tinygltf::Model model;
    tinygltf::TinyGLTF loader;
    std::string err, warn;

    bool isBinary = filepath.ends_with(".glb") || filepath.ends_with(".GLB");
    bool ret = isBinary
        ? loader.LoadBinaryFromFile(&model, &err, &warn, filepath)
        : loader.LoadASCIIFromFile(&model, &err, &warn, filepath);

    if (!ret || model.meshes.empty()) {
        std::cerr << "[GLBAssetLoader] Failed to load '" << filepath << "': " << err << "\n";
        return result;
    }

    const auto& primitive = model.meshes[0].primitives[0];
    if (primitive.attributes.contains("POSITION")) {
        const auto& accessor = model.accessors[primitive.attributes.at("POSITION")];
        const auto& bufferView = model.bufferViews[accessor.bufferView];
        const auto& buffer = model.buffers[bufferView.buffer];
        const float* positions = reinterpret_cast<const float*>(&buffer.data[bufferView.byteOffset + accessor.byteOffset]);
        result.Positions.assign(positions, positions + accessor.count * 3);
    }

    if (primitive.indices >= 0) {
        const auto& accessor = model.accessors[primitive.indices];
        const auto& bufferView = model.bufferViews[accessor.bufferView];
        const auto& buffer = model.buffers[bufferView.buffer];
        const uint8_t* raw = &buffer.data[bufferView.byteOffset + accessor.byteOffset];

        for (size_t i = 0; i < accessor.count; ++i) {
            if (accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
                result.Indices.push_back(reinterpret_cast<const uint16_t*>(raw)[i]);
            } else if (accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
                result.Indices.push_back(reinterpret_cast<const uint32_t*>(raw)[i]);
            }
        }
    }

    result.Valid = !result.Positions.empty();
    return result;
}

} // namespace BGE
