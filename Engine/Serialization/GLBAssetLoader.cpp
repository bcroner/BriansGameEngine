#define TINYGLTF_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <tiny_gltf.h>
#include "GLBAssetLoader.hpp"
#include "generative_bridge/BdbPbrBridge.hpp"
#include <glm/gtc/type_ptr.hpp>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/quaternion.hpp>
#include <cmath>
#include <algorithm>
#include <cstring>
#include <filesystem>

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
        if (!ch.Scales.empty()) {
            const auto& keys = ch.Scales;
            if (t <= keys.front().Time) pose.S[ch.JointIndex] = keys.front().Value;
            else if (t >= keys.back().Time) pose.S[ch.JointIndex] = keys.back().Value;
            else for (size_t i = 0; i + 1 < keys.size(); ++i) {
                if (t < keys[i].Time || t > keys[i + 1].Time) continue;
                const float a = (t - keys[i].Time) / std::max(0.00001f, keys[i + 1].Time - keys[i].Time);
                pose.S[ch.JointIndex] = glm::mix(keys[i].Value, keys[i + 1].Value, a);
                break;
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

namespace {

// Reads an accessor as floats, honouring byteStride, component type and normalisation, with every
// element checked against the buffer. Returns an empty vector if the accessor is unusable.
std::vector<float> ReadFloats(const tinygltf::Model& model, int accessor, int components) {
    std::vector<float> out;
    if (accessor < 0 || accessor >= static_cast<int>(model.accessors.size())) return out;
    const auto& acc = model.accessors[accessor];
    if (tinygltf::GetNumComponentsInType(acc.type) != components) return out;
    if (acc.bufferView < 0) { out.assign(acc.count * components, 0.0f); return out; }
    const auto& bv = model.bufferViews[acc.bufferView];
    const auto& data = model.buffers[bv.buffer].data;
    const int stride = acc.ByteStride(bv);
    const int size = tinygltf::GetComponentSizeInBytes(acc.componentType);
    if (stride <= 0 || size <= 0 || acc.count == 0) return out;
    const size_t base = bv.byteOffset + acc.byteOffset;
    if (base + (acc.count - 1) * stride + static_cast<size_t>(size) * components > data.size()) return out;

    out.resize(acc.count * components);
    for (size_t i = 0; i < acc.count; ++i) for (int c = 0; c < components; ++c) {
        const uint8_t* p = data.data() + base + i * stride + static_cast<size_t>(c) * size;
        float v = 0.0f;
        auto as = [p](auto x) { std::memcpy(&x, p, sizeof(x)); return x; };
        switch (acc.componentType) {
            case TINYGLTF_COMPONENT_TYPE_FLOAT:          v = as(float{}); break;
            case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:  v = as(uint8_t{});  if (acc.normalized) v /= 255.0f; break;
            case TINYGLTF_COMPONENT_TYPE_BYTE:           v = as(int8_t{});   if (acc.normalized) v = std::max(v / 127.0f, -1.0f); break;
            case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: v = as(uint16_t{}); if (acc.normalized) v /= 65535.0f; break;
            case TINYGLTF_COMPONENT_TYPE_SHORT:          v = as(int16_t{});  if (acc.normalized) v = std::max(v / 32767.0f, -1.0f); break;
            default: return {};
        }
        out[i * components + c] = v;
    }
    return out;
}

std::vector<uint32_t> ReadIndices(const tinygltf::Model& model, int accessor) {
    std::vector<uint32_t> out;
    if (accessor < 0 || accessor >= static_cast<int>(model.accessors.size())) return out;
    const auto& acc = model.accessors[accessor];
    if (acc.bufferView < 0) return out;
    const auto& bv = model.bufferViews[acc.bufferView];
    const auto& data = model.buffers[bv.buffer].data;
    const size_t size = tinygltf::GetComponentSizeInBytes(acc.componentType), base = bv.byteOffset + acc.byteOffset;
    if (base + acc.count * size > data.size()) return out;
    out.reserve(acc.count);
    for (size_t i = 0; i < acc.count; ++i) {
        const uint8_t* p = data.data() + base + i * size;
        if (size == 1) out.push_back(*p);
        else if (size == 2) { uint16_t v; std::memcpy(&v, p, 2); out.push_back(v); }
        else { uint32_t v; std::memcpy(&v, p, 4); out.push_back(v); }
    }
    return out;
}

glm::mat4 NodeMatrix(const tinygltf::Node& n) {
    if (n.matrix.size() == 16) return glm::mat4(glm::make_mat4(n.matrix.data()));
    glm::mat4 m(1.0f);
    if (n.translation.size() == 3) m = glm::translate(m, glm::vec3(n.translation[0], n.translation[1], n.translation[2]));
    if (n.rotation.size() == 4) m *= glm::mat4_cast(glm::quat(static_cast<float>(n.rotation[3]), static_cast<float>(n.rotation[0]), static_cast<float>(n.rotation[1]), static_cast<float>(n.rotation[2])));
    if (n.scale.size() == 3) m = glm::scale(m, glm::vec3(n.scale[0], n.scale[1], n.scale[2]));
    return m;
}

struct MeshUse { int Mesh; glm::mat4 World; bool Skinned; };

void CollectMeshes(const tinygltf::Model& model, int node, const glm::mat4& parent, int depth, std::vector<MeshUse>& out) {
    if (node < 0 || node >= static_cast<int>(model.nodes.size()) || depth > 64) return;
    const auto& n = model.nodes[node];
    const glm::mat4 world = parent * NodeMatrix(n);
    // glTF: a skinned mesh ignores its own node's transform.
    if (n.mesh >= 0 && n.mesh < static_cast<int>(model.meshes.size())) out.push_back({n.mesh, n.skin >= 0 ? glm::mat4(1.0f) : world, n.skin >= 0});
    for (int c : n.children) CollectMeshes(model, c, world, depth + 1, out);
}

void AppendPrimitive(const tinygltf::Model& model, const tinygltf::Primitive& prim, const MeshUse& use, MeshData& out) {
    if (prim.mode != TINYGLTF_MODE_TRIANGLES && prim.mode != -1) return;
    auto attr = [&](const char* n) { const auto it = prim.attributes.find(n); return it == prim.attributes.end() ? -1 : it->second; };
    const auto pos = ReadFloats(model, attr("POSITION"), 3);
    if (pos.empty()) return;
    const size_t count = pos.size() / 3;
    const auto first = static_cast<uint32_t>(out.Positions.size() / 3);

    std::vector<uint32_t> idx = ReadIndices(model, prim.indices);
    if (prim.indices < 0) { idx.resize(count); for (size_t i = 0; i < count; ++i) idx[i] = static_cast<uint32_t>(i); }
    idx.resize(idx.size() / 3 * 3);
    if (std::any_of(idx.begin(), idx.end(), [&](uint32_t i) { return i >= count; })) return;

    auto nrm = ReadFloats(model, attr("NORMAL"), 3);
    if (nrm.size() != pos.size()) { // smooth normals from the triangles
        nrm.assign(pos.size(), 0.0f);
        for (size_t t = 0; t + 2 < idx.size(); t += 3) {
            const glm::vec3 a = glm::make_vec3(&pos[idx[t] * 3]), b = glm::make_vec3(&pos[idx[t + 1] * 3]), c = glm::make_vec3(&pos[idx[t + 2] * 3]);
            const glm::vec3 n = glm::cross(b - a, c - a);
            for (int k = 0; k < 3; ++k) for (int x = 0; x < 3; ++x) nrm[idx[t + k] * 3 + x] += n[x];
        }
    }
    auto uv = ReadFloats(model, attr("TEXCOORD_0"), 2);
    if (uv.size() != count * 2) uv.assign(count * 2, 0.0f);
    const auto joints = ReadFloats(model, attr("JOINTS_0"), 4);
    const auto weights = ReadFloats(model, attr("WEIGHTS_0"), 4);
    const bool skinned = use.Skinned && joints.size() == count * 4 && weights.size() == count * 4;

    const glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(use.World)));
    for (size_t i = 0; i < count; ++i) {
        const glm::vec3 p = glm::vec3(use.World * glm::vec4(glm::make_vec3(&pos[i * 3]), 1.0f));
        glm::vec3 n = normalMatrix * glm::make_vec3(&nrm[i * 3]);
        const float len = glm::length(n);
        n = len > 1e-12f ? n / len : glm::vec3(0, 1, 0);
        out.Positions.insert(out.Positions.end(), {p.x, p.y, p.z});
        out.Normals.insert(out.Normals.end(), {n.x, n.y, n.z});
        for (int k = 0; k < 4; ++k) {
            out.Joints.push_back(skinned ? static_cast<uint16_t>(joints[i * 4 + k]) : 0);
            out.Weights.push_back(skinned ? weights[i * 4 + k] : (k == 0 ? 1.0f : 0.0f));
        }
    }
    out.UVs.insert(out.UVs.end(), uv.begin(), uv.end());

    SubMeshData sub;
    sub.IndexOffset = static_cast<uint32_t>(out.Indices.size());
    sub.IndexCount = static_cast<uint32_t>(idx.size());
    for (uint32_t i : idx) out.Indices.push_back(first + i);
    if (prim.material >= 0 && prim.material < static_cast<int>(model.materials.size())) {
        const auto& mat = model.materials[prim.material];
        const auto& pbr = mat.pbrMetallicRoughness;
        if (pbr.baseColorFactor.size() == 4)
            sub.BaseColorFactor = {pbr.baseColorFactor[0], pbr.baseColorFactor[1], pbr.baseColorFactor[2], pbr.baseColorFactor[3]};
        sub.MetallicFactor = static_cast<float>(pbr.metallicFactor);
        sub.RoughnessFactor = static_cast<float>(pbr.roughnessFactor);
        sub.AlbedoTexture = ExtractImage(model, pbr.baseColorTexture.index);
        sub.NormalTexture = ExtractImage(model, mat.normalTexture.index);
    }
    out.SubMeshes.push_back(std::move(sub));
}

} // namespace

MeshData GLBAssetLoader::LoadGLTFOrGLB(const std::string& filepath) {
    MeshData result;
    tinygltf::Model model; tinygltf::TinyGLTF loader; std::string err, warn;
    std::string ext = std::filesystem::path(filepath).extension().string();
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    const bool ret = ext == ".glb" ? loader.LoadBinaryFromFile(&model, &err, &warn, filepath)
                                   : loader.LoadASCIIFromFile(&model, &err, &warn, filepath);
    if (!ret || model.meshes.empty()) return result;

    std::vector<MeshUse> uses;
    if (!model.scenes.empty()) {
        const int scene = std::clamp(model.defaultScene, 0, static_cast<int>(model.scenes.size()) - 1);
        for (int root : model.scenes[scene].nodes) CollectMeshes(model, root, glm::mat4(1.0f), 0, uses);
    }
    if (uses.empty()) for (size_t i = 0; i < model.meshes.size(); ++i) uses.push_back({static_cast<int>(i), glm::mat4(1.0f), !model.skins.empty()});
    for (const auto& use : uses) for (const auto& prim : model.meshes[use.Mesh].primitives) AppendPrimitive(model, prim, use, result);

    if (result.SubMeshes.size() == 1) {
        auto& only = result.SubMeshes.front();
        result.BaseColorFactor = only.BaseColorFactor;
        result.MetallicFactor = only.MetallicFactor;
        result.RoughnessFactor = only.RoughnessFactor;
        result.AlbedoTexture = std::move(only.AlbedoTexture);
        result.NormalTexture = std::move(only.NormalTexture);
        result.SubMeshes.clear();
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

        const auto ibm = ReadFloats(model, skin.inverseBindMatrices, 16);
        for (size_t i = 0; i < std::min(jCount, ibm.size() / 16); ++i) result.Skeleton.InverseBindMatrices[i] = glm::make_mat4(&ibm[i * 16]);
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
                const auto times = ReadFloats(model, samp.input, 1);
                const int comps = ch.target_path == "rotation" ? 4 : 3;
                auto vals = ReadFloats(model, samp.output, comps);
                if (samp.interpolation == "CUBICSPLINE") { // keep the values, drop the tangents
                    std::vector<float> v;
                    for (size_t k = 0; k < times.size() && (k * 3 + 2) * comps <= vals.size(); ++k)
                        for (int c = 0; c < comps; ++c) v.push_back(vals[(k * 3 + 1) * comps + c]);
                    vals = std::move(v);
                }
                if (times.empty() || vals.size() < times.size() * comps) continue;

                JointChannel jc; jc.JointIndex = jIdx;
                for (size_t k = 0; k < times.size(); ++k) {
                    clip.Duration = std::max(clip.Duration, times[k]);
                    const float* v = &vals[k * comps];
                    if (ch.target_path == "translation") jc.Translations.push_back({times[k], {v[0], v[1], v[2]}});
                    else if (ch.target_path == "rotation") jc.Rotations.push_back({times[k], glm::quat(v[3], v[0], v[1], v[2])});
                    else if (ch.target_path == "scale") jc.Scales.push_back({times[k], {v[0], v[1], v[2]}});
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

    result.Valid = !result.Positions.empty() && !result.Indices.empty();
    return result;
}

MeshData LoadMeshAsset(const std::string& filepath) {
    if (filepath.ends_with(".bdb") || filepath.ends_with(".BDB")) return brians_engine::ddg::LoadBdbAsPbrMesh(filepath);
    return GLBAssetLoader::LoadGLTFOrGLB(filepath);
}

bool SaveMeshAsGLB(const MeshData& mesh, const std::string& filepath) {
    const size_t verts = mesh.Positions.size() / 3;
    if (verts == 0 || mesh.Indices.empty() || mesh.Normals.size() != verts * 3 || mesh.UVs.size() != verts * 2) return false;
    tinygltf::Model model;
    model.asset.version = "2.0";
    model.asset.generator = "BriansGameEngine";
    model.buffers.emplace_back();
    auto add = [&model](const void* data, size_t bytes, int target, int component, int type, size_t count) {
        auto& buffer = model.buffers[0].data;
        tinygltf::BufferView view;
        view.buffer = 0;
        view.byteOffset = buffer.size();
        view.byteLength = bytes;
        view.target = target;
        const auto* p = static_cast<const unsigned char*>(data);
        buffer.insert(buffer.end(), p, p + bytes);
        model.bufferViews.push_back(view);
        tinygltf::Accessor acc;
        acc.bufferView = static_cast<int>(model.bufferViews.size()) - 1;
        acc.componentType = component;
        acc.type = type;
        acc.count = count;
        model.accessors.push_back(acc);
        return static_cast<int>(model.accessors.size()) - 1;
    };
    tinygltf::Primitive prim;
    prim.mode = TINYGLTF_MODE_TRIANGLES;
    prim.material = 0;
    prim.attributes["POSITION"] = add(mesh.Positions.data(), verts * 12, TINYGLTF_TARGET_ARRAY_BUFFER, TINYGLTF_COMPONENT_TYPE_FLOAT, TINYGLTF_TYPE_VEC3, verts);
    auto& pos = model.accessors.back();
    pos.minValues.assign(3, 1e30);
    pos.maxValues.assign(3, -1e30);
    for (size_t i = 0; i < verts * 3; ++i) {
        pos.minValues[i % 3] = std::min<double>(pos.minValues[i % 3], mesh.Positions[i]);
        pos.maxValues[i % 3] = std::max<double>(pos.maxValues[i % 3], mesh.Positions[i]);
    }
    prim.attributes["NORMAL"] = add(mesh.Normals.data(), verts * 12, TINYGLTF_TARGET_ARRAY_BUFFER, TINYGLTF_COMPONENT_TYPE_FLOAT, TINYGLTF_TYPE_VEC3, verts);
    prim.attributes["TEXCOORD_0"] = add(mesh.UVs.data(), verts * 8, TINYGLTF_TARGET_ARRAY_BUFFER, TINYGLTF_COMPONENT_TYPE_FLOAT, TINYGLTF_TYPE_VEC2, verts);
    prim.indices = add(mesh.Indices.data(), mesh.Indices.size() * 4, TINYGLTF_TARGET_ELEMENT_ARRAY_BUFFER, TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT, TINYGLTF_TYPE_SCALAR, mesh.Indices.size());

    tinygltf::Material mat;
    const auto& c = mesh.BaseColorFactor;
    mat.pbrMetallicRoughness.baseColorFactor = {c.r, c.g, c.b, c.a};
    mat.pbrMetallicRoughness.metallicFactor = mesh.MetallicFactor;
    mat.pbrMetallicRoughness.roughnessFactor = mesh.RoughnessFactor;
    model.materials.push_back(mat);
    tinygltf::Mesh m;
    m.primitives.push_back(prim);
    model.meshes.push_back(m);
    tinygltf::Node node;
    node.mesh = 0;
    model.nodes.push_back(node);
    model.scenes.emplace_back();
    model.scenes[0].nodes = {0};
    model.defaultScene = 0;

    std::error_code ec;
    if (const auto dir = std::filesystem::path(filepath).parent_path(); !dir.empty()) std::filesystem::create_directories(dir, ec);
    return tinygltf::TinyGLTF().WriteGltfSceneToFile(&model, filepath, true, true, false, true);
}

} // namespace BGE
