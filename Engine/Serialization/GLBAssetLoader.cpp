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

namespace {
struct JointPose {
    std::vector<glm::vec3> T;
    std::vector<glm::quat> R;
    std::vector<glm::vec3> S;
};

JointPose SampleClipPose(
    const SkeletonData& skel,
    const std::vector<JointChannel>& channels,
    float duration,
    float timeSec
) {
    size_t n = skel.JointNodes.size();
    JointPose pose{skel.RestTranslations, skel.RestRotations, skel.RestScales};
    float t = (duration > 0.0001f) ? std::fmod(std::max(0.0f, timeSec), duration) : 0.0f;

    for (const auto& ch : channels) {
        if (ch.JointIndex < 0 || ch.JointIndex >= static_cast<int>(n)) continue;
        if (!ch.Translations.empty()) {
            if (ch.Translations.size() == 1 || t <= ch.Translations.front().Time) {
                pose.T[ch.JointIndex] = ch.Translations.front().Value;
            } else if (t >= ch.Translations.back().Time) {
                pose.T[ch.JointIndex] = ch.Translations.back().Value;
            } else {
                for (size_t i = 0; i + 1 < ch.Translations.size(); ++i) {
                    if (t >= ch.Translations[i].Time && t <= ch.Translations[i + 1].Time) {
                        float dt = std::max(0.00001f, ch.Translations[i + 1].Time - ch.Translations[i].Time);
                        float a = (t - ch.Translations[i].Time) / dt;
                        pose.T[ch.JointIndex] = glm::mix(ch.Translations[i].Value, ch.Translations[i + 1].Value, a);
                        break;
                    }
                }
            }
        }
        if (!ch.Rotations.empty()) {
            if (ch.Rotations.size() == 1 || t <= ch.Rotations.front().Time) {
                pose.R[ch.JointIndex] = ch.Rotations.front().Value;
            } else if (t >= ch.Rotations.back().Time) {
                pose.R[ch.JointIndex] = ch.Rotations.back().Value;
            } else {
                for (size_t i = 0; i + 1 < ch.Rotations.size(); ++i) {
                    if (t >= ch.Rotations[i].Time && t <= ch.Rotations[i + 1].Time) {
                        float dt = std::max(0.00001f, ch.Rotations[i + 1].Time - ch.Rotations[i].Time);
                        float a = (t - ch.Rotations[i].Time) / dt;
                        pose.R[ch.JointIndex] = glm::slerp(ch.Rotations[i].Value, ch.Rotations[i + 1].Value, a);
                        break;
                    }
                }
            }
        }
    }
    return pose;
}
} // namespace

int SkeletonData::FindClipIndex(const std::string& clipName) const {
    if (Clips.empty() || clipName.empty()) return 0;
    auto toLower = [](std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    };
    std::string target = toLower(clipName);
    for (size_t i = 0; i < Clips.size(); ++i) {
        if (toLower(Clips[i].Name) == target) return static_cast<int>(i);
    }
    for (size_t i = 0; i < Clips.size(); ++i) {
        if (toLower(Clips[i].Name).find(target) != std::string::npos) return static_cast<int>(i);
    }
    try {
        int idx = std::stoi(clipName);
        return std::clamp(idx, 0, static_cast<int>(Clips.size()) - 1);
    } catch (...) {}
    return 0;
}

std::vector<glm::vec3> SkeletonData::EvaluateBoneGlobalPositions(
    float timeSec,
    int clipIndex,
    int prevClipIndex,
    float prevTimeSec,
    float blendAlpha
) const {
    size_t n = JointNodes.size();
    std::vector<glm::vec3> positions(n, glm::vec3(0.0f));
    if (!HasSkin || n == 0) return positions;
    auto skinMats = EvaluateBoneMatrices(timeSec, clipIndex, prevClipIndex, prevTimeSec, blendAlpha);
    for (size_t i = 0; i < n; ++i) {
        glm::mat4 globalM = skinMats[i] * glm::inverse(InverseBindMatrices[i]);
        positions[i] = glm::vec3(globalM[3]);
    }
    return positions;
}

std::vector<glm::mat4> SkeletonData::EvaluateBoneMatrices(
    float timeSec,
    int clipIndex,
    int prevClipIndex,
    float prevTimeSec,
    float blendAlpha
) const {
    size_t n = JointNodes.size();
    std::vector<glm::mat4> out(n, glm::mat4(1.0f));
    if (!HasSkin || n == 0) return out;

    const auto* activeChannels = &Channels;
    float activeDuration = Duration;
    if (!Clips.empty()) {
        int clampedIdx = std::clamp(clipIndex, 0, static_cast<int>(Clips.size()) - 1);
        activeChannels = &Clips[clampedIdx].Channels;
        activeDuration = Clips[clampedIdx].Duration;
    }

    JointPose pose = SampleClipPose(*this, *activeChannels, activeDuration, timeSec);

    float alpha = std::clamp(blendAlpha, 0.0f, 1.0f);
    if (alpha < 0.999f && prevClipIndex >= 0 && !Clips.empty()) {
        int prevClamped = std::clamp(prevClipIndex, 0, static_cast<int>(Clips.size()) - 1);
        if (prevClamped != std::clamp(clipIndex, 0, static_cast<int>(Clips.size()) - 1)) {
            JointPose prevPose = SampleClipPose(*this, Clips[prevClamped].Channels, Clips[prevClamped].Duration, prevTimeSec);
            for (size_t i = 0; i < n; ++i) {
                pose.T[i] = glm::mix(prevPose.T[i], pose.T[i], alpha);
                pose.R[i] = glm::normalize(glm::slerp(prevPose.R[i], pose.R[i], alpha));
                pose.S[i] = glm::mix(prevPose.S[i], pose.S[i], alpha);
            }
        }
    }

    std::vector<glm::mat4> globalTransforms(n, glm::mat4(1.0f));
    std::vector<bool> computed(n, false);
    auto computeGlobal = [&](auto& self, size_t idx) -> glm::mat4 {
        if (computed[idx]) return globalTransforms[idx];
        glm::mat4 local = glm::translate(glm::mat4(1.0f), pose.T[idx])
                        * glm::mat4_cast(pose.R[idx])
                        * glm::scale(glm::mat4(1.0f), pose.S[idx]);
        int parent = ParentJoints[idx];
        globalTransforms[idx] = (parent >= 0 && parent < static_cast<int>(n))
            ? self(self, static_cast<size_t>(parent)) * local
            : local;
        computed[idx] = true;
        return globalTransforms[idx];
    };

    for (size_t i = 0; i < n; ++i) {
        out[i] = computeGlobal(computeGlobal, i) * InverseBindMatrices[i];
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

// Merges every primitive of a static mesh, keeping one sub-mesh per material.
static MeshData LoadMultiMaterialMesh(const tinygltf::Model& model) {
    MeshData out;
    auto bytes = [&](const tinygltf::Accessor& acc) {
        const auto& bv = model.bufferViews[acc.bufferView];
        return &model.buffers[bv.buffer].data[bv.byteOffset + acc.byteOffset];
    };
    for (const auto& prim : model.meshes[0].primitives) {
        if (!prim.attributes.contains("POSITION")) continue;
        const uint32_t base = static_cast<uint32_t>(out.Positions.size() / 3);
        const size_t count = model.accessors[prim.attributes.at("POSITION")].count;
        auto append = [&](const char* name, std::vector<float>& to, size_t width) {
            auto it = prim.attributes.find(name);
            if (it == prim.attributes.end()) { to.resize(to.size() + count * width, 0.0f); return; }
            const auto& acc = model.accessors[it->second];
            const uint8_t* from = bytes(acc);
            const size_t stride = acc.ByteStride(model.bufferViews[acc.bufferView]);
            for (size_t i = 0; i < count; ++i) {
                const float* f = reinterpret_cast<const float*>(from + i * stride);
                to.insert(to.end(), f, f + width);
            }
        };
        append("POSITION", out.Positions, 3);
        append("NORMAL", out.Normals, 3);
        append("TEXCOORD_0", out.UVs, 2);

        SubMeshData sub;
        sub.IndexOffset = static_cast<uint32_t>(out.Indices.size());
        if (prim.indices >= 0) {
            const auto& acc = model.accessors[prim.indices];
            const uint8_t* raw = bytes(acc);
            for (size_t i = 0; i < acc.count; ++i) {
                uint32_t index = 0;
                if (acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) index = raw[i];
                else if (acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) index = reinterpret_cast<const uint16_t*>(raw)[i];
                else index = reinterpret_cast<const uint32_t*>(raw)[i];
                out.Indices.push_back(base + index);
            }
        } else {
            for (uint32_t i = 0; i < count; ++i) out.Indices.push_back(base + i);
        }
        sub.IndexCount = static_cast<uint32_t>(out.Indices.size()) - sub.IndexOffset;
        if (prim.material >= 0 && prim.material < static_cast<int>(model.materials.size())) {
            const auto& pbr = model.materials[prim.material].pbrMetallicRoughness;
            if (pbr.baseColorFactor.size() == 4)
                sub.BaseColorFactor = {pbr.baseColorFactor[0], pbr.baseColorFactor[1], pbr.baseColorFactor[2], pbr.baseColorFactor[3]};
            sub.MetallicFactor = static_cast<float>(pbr.metallicFactor);
            sub.RoughnessFactor = static_cast<float>(pbr.roughnessFactor);
            sub.AlbedoTexture = ExtractImage(model, pbr.baseColorTexture.index);
        }
        out.SubMeshes.push_back(std::move(sub));
    }
    out.Valid = !out.Positions.empty();
    return out;
}

MeshData GLBAssetLoader::LoadGLTFOrGLB(const std::string& filepath) {
    MeshData result;
    tinygltf::Model model; tinygltf::TinyGLTF loader; std::string err, warn;
    bool isBin = filepath.ends_with(".glb") || filepath.ends_with(".GLB");
    bool ret = isBin ? loader.LoadBinaryFromFile(&model, &err, &warn, filepath)
                     : loader.LoadASCIIFromFile(&model, &err, &warn, filepath);
    if (!ret || model.meshes.empty()) return result;

    if (model.meshes[0].primitives.empty()) return result;
    if (model.meshes[0].primitives.size() > 1 && model.skins.empty()) return LoadMultiMaterialMesh(model);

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
