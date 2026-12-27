#define TINYGLTF_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <tiny_gltf.h>
#include "GLBAssetLoader.hpp"
#include <glm/gtc/type_ptr.hpp>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/quaternion.hpp>
#include <cmath>
#include <algorithm>

namespace BGE {

std::vector<glm::mat4> SkeletonData::EvaluateBoneMatrices(float timeSec, int clipIndex) const {
    const auto* activeChannels = &Channels;
    float activeDuration = Duration;
    if (!Clips.empty()) {
        int clampedIdx = std::clamp(clipIndex, 0, static_cast<int>(Clips.size()) - 1);
        activeChannels = &Clips[clampedIdx].Channels;
        activeDuration = Clips[clampedIdx].Duration;
    }
    size_t n = JointNodes.size();
    std::vector<glm::mat4> out(n, glm::mat4(1.0f));
    if (!HasSkin || n == 0) return out;

    float t = (activeDuration > 0.0001f) ? std::fmod(std::max(0.0f, timeSec), activeDuration) : 0.0f;
    auto trans = RestTranslations;
    auto rots = RestRotations;

    for (const auto& ch : *activeChannels) {
        if (ch.JointIndex < 0 || ch.JointIndex >= static_cast<int>(n)) continue;
        if (!ch.Translations.empty()) {
            trans[ch.JointIndex] = ch.Translations.back().Value;
            for (size_t i = 0; i + 1 < ch.Translations.size(); ++i) {
                if (t >= ch.Translations[i].Time && t <= ch.Translations[i + 1].Time) {
                    float f = (t - ch.Translations[i].Time) / std::max(0.0001f, ch.Translations[i + 1].Time - ch.Translations[i].Time);
                    trans[ch.JointIndex] = glm::mix(ch.Translations[i].Value, ch.Translations[i + 1].Value, f);
                    break;
                }
            }
        }
        if (!ch.Rotations.empty()) {
            rots[ch.JointIndex] = ch.Rotations.back().Value;
            for (size_t i = 0; i + 1 < ch.Rotations.size(); ++i) {
                if (t >= ch.Rotations[i].Time && t <= ch.Rotations[i + 1].Time) {
                    float f = (t - ch.Rotations[i].Time) / std::max(0.0001f, ch.Rotations[i + 1].Time - ch.Rotations[i].Time);
                    rots[ch.JointIndex] = glm::slerp(ch.Rotations[i].Value, ch.Rotations[i + 1].Value, f);
                    break;
                }
            }
        }
    }

    std::vector<glm::mat4> globals(n, glm::mat4(1.0f));
    for (size_t i = 0; i < n; ++i) {
        glm::mat4 local = glm::translate(glm::mat4(1.0f), trans[i]) * glm::toMat4(rots[i]) * glm::scale(glm::mat4(1.0f), RestScales[i]);
        int p = ParentJoints[i];
        globals[i] = (p >= 0 && p < static_cast<int>(i)) ? (globals[p] * local) : local;
        out[i] = globals[i] * InverseBindMatrices[i];
    }
    return out;
}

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
    size_t vCount = result.Positions.size() / 3;
    if (prim.attributes.contains("NORMAL")) {
        const auto& acc = model.accessors[prim.attributes.at("NORMAL")];
        const auto& bv = model.bufferViews[acc.bufferView];
        const float* n = reinterpret_cast<const float*>(&model.buffers[bv.buffer].data[bv.byteOffset + acc.byteOffset]);
        result.Normals.assign(n, n + acc.count * 3);
    } else { result.Normals.resize(vCount * 3, 0.0f); }

    if (prim.attributes.contains("TEXCOORD_0")) {
        const auto& acc = model.accessors[prim.attributes.at("TEXCOORD_0")];
        const auto& bv = model.bufferViews[acc.bufferView];
        const float* uv = reinterpret_cast<const float*>(&model.buffers[bv.buffer].data[bv.byteOffset + acc.byteOffset]);
        result.UVs.assign(uv, uv + acc.count * 2);
    } else { result.UVs.resize(vCount * 2, 0.0f); }

    result.Joints.resize(vCount * 4, 0);
    result.Weights.resize(vCount * 4, 0.0f);
    for (size_t i = 0; i < vCount; ++i) result.Weights[i * 4] = 1.0f;

    if (prim.attributes.contains("JOINTS_0") && prim.attributes.contains("WEIGHTS_0")) {
        const auto& jAcc = model.accessors[prim.attributes.at("JOINTS_0")];
        const auto& jBv = model.bufferViews[jAcc.bufferView];
        const uint8_t* jRaw = &model.buffers[jBv.buffer].data[jBv.byteOffset + jAcc.byteOffset];
        for (size_t i = 0; i < jAcc.count * 4; ++i) {
            result.Joints[i] = (jAcc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) ? jRaw[i] : reinterpret_cast<const uint16_t*>(jRaw)[i];
        }
        const auto& wAcc = model.accessors[prim.attributes.at("WEIGHTS_0")];
        const auto& wBv = model.bufferViews[wAcc.bufferView];
        const float* wPtr = reinterpret_cast<const float*>(&model.buffers[wBv.buffer].data[wBv.byteOffset + wAcc.byteOffset]);
        result.Weights.assign(wPtr, wPtr + wAcc.count * 4);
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

    if (!model.skins.empty()) {
        const auto& skin = model.skins[0];
        size_t jCount = skin.joints.size();
        result.Skeleton.JointNodes = skin.joints;
        result.Skeleton.ParentJoints.assign(jCount, -1);
        result.Skeleton.InverseBindMatrices.assign(jCount, glm::mat4(1.0f));
        result.Skeleton.RestTranslations.assign(jCount, glm::vec3(0.0f));
        result.Skeleton.RestRotations.assign(jCount, glm::quat(1, 0, 0, 0));
        result.Skeleton.RestScales.assign(jCount, glm::vec3(1.0f));

        if (skin.inverseBindMatrices >= 0) {
            const auto& acc = model.accessors[skin.inverseBindMatrices];
            const auto& bv = model.bufferViews[acc.bufferView];
            const float* mPtr = reinterpret_cast<const float*>(&model.buffers[bv.buffer].data[bv.byteOffset + acc.byteOffset]);
            for (size_t i = 0; i < std::min(jCount, acc.count); ++i) result.Skeleton.InverseBindMatrices[i] = glm::make_mat4(mPtr + i * 16);
        }
        for (size_t i = 0; i < jCount; ++i) {
            const auto& node = model.nodes[skin.joints[i]];
            if (node.translation.size() == 3) result.Skeleton.RestTranslations[i] = {node.translation[0], node.translation[1], node.translation[2]};
            if (node.rotation.size() == 4) result.Skeleton.RestRotations[i] = glm::quat(node.rotation[3], node.rotation[0], node.rotation[1], node.rotation[2]);
            if (node.scale.size() == 3) result.Skeleton.RestScales[i] = {node.scale[0], node.scale[1], node.scale[2]};
            for (int child : node.children) {
                for (size_t cIdx = 0; cIdx < jCount; ++cIdx)
                    if (skin.joints[cIdx] == child) result.Skeleton.ParentJoints[cIdx] = static_cast<int>(i);
            }
        }
        for (size_t aIdx = 0; aIdx < model.animations.size(); ++aIdx) {
            const auto& anim = model.animations[aIdx];
            AnimationClipData clip;
            clip.Name = anim.name.empty() ? ("Clip_" + std::to_string(aIdx)) : anim.name;
            for (const auto& ch : anim.channels) {
                int jIdx = -1;
                for (size_t i = 0; i < jCount; ++i) if (skin.joints[i] == ch.target_node) jIdx = static_cast<int>(i);
                if (jIdx < 0) continue;
                const auto& samp = anim.samplers[ch.sampler];
                const auto& inAcc = model.accessors[samp.input];
                const auto& inBv = model.bufferViews[inAcc.bufferView];
                const float* times = reinterpret_cast<const float*>(&model.buffers[inBv.buffer].data[inBv.byteOffset + inAcc.byteOffset]);
                const auto& outAcc = model.accessors[samp.output];
                const auto& outBv = model.bufferViews[outAcc.bufferView];
                const float* vals = reinterpret_cast<const float*>(&model.buffers[outBv.buffer].data[outBv.byteOffset + outAcc.byteOffset]);

                JointChannel jc; jc.JointIndex = jIdx;
                for (size_t k = 0; k < inAcc.count; ++k) {
                    clip.Duration = std::max(clip.Duration, times[k]);
                    if (ch.target_path == "translation") jc.Translations.push_back({times[k], {vals[k*3], vals[k*3+1], vals[k*3+2]}});
                    else if (ch.target_path == "rotation") jc.Rotations.push_back({times[k], glm::quat(vals[k*4+3], vals[k*4], vals[k*4+1], vals[k*4+2])});
                }
                clip.Channels.push_back(std::move(jc));
            }
            if (aIdx == 0) {
                result.Skeleton.Channels = clip.Channels;
                result.Skeleton.Duration = clip.Duration;
            }
            result.Skeleton.Clips.push_back(std::move(clip));
        }
        result.Skeleton.HasSkin = true;
    }

    result.Valid = !result.Positions.empty();
    return result;
}

} // namespace BGE
