#pragma once
#include "DdgSceneRuntime.hpp"
#include "Serialization/GLBAssetLoader.hpp"
#include <algorithm>
#include <cmath>

namespace brians_engine::ddg {

inline BGE::MeshData LoadBdbAsPbrMesh(const std::string& bdb_path) {
    BGE::MeshData out{};
    LoadedDdgMesh ddg = DdgSceneRuntime::load_from_file(bdb_path);
    if (ddg.vertices.empty() || ddg.faces.empty()) return out;

    const size_t n = ddg.vertices.size();
    out.Positions.resize(n * 3, 0.0f);
    out.Normals.resize(n * 3, 0.0f);
    out.UVs.resize(n * 2, 0.0f);

    std::vector<Vec3f> accum_n(n, Vec3f{});
    for (const auto& f : ddg.faces) {
        if (f[0] >= n || f[1] >= n || f[2] >= n) continue;
        Vec3f fn = cross(ddg.vertices[f[1]] - ddg.vertices[f[0]],
                         ddg.vertices[f[2]] - ddg.vertices[f[0]]);
        accum_n[f[0]] = accum_n[f[0]] + fn;
        accum_n[f[1]] = accum_n[f[1]] + fn;
        accum_n[f[2]] = accum_n[f[2]] + fn;
        out.Indices.push_back(f[0]);
        out.Indices.push_back(f[1]);
        out.Indices.push_back(f[2]);
    }

    for (size_t i = 0; i < n; ++i) {
        const Vec3f& v = ddg.vertices[i];
        out.Positions[i * 3 + 0] = v.x;
        out.Positions[i * 3 + 1] = v.y;
        out.Positions[i * 3 + 2] = v.z;

        float nl = length(accum_n[i]);
        Vec3f nn = (nl > 1e-6f) ? (accum_n[i] * (1.0f / nl)) : Vec3f{0.0f, 1.0f, 0.0f};
        out.Normals[i * 3 + 0] = nn.x;
        out.Normals[i * 3 + 1] = nn.y;
        out.Normals[i * 3 + 2] = nn.z;

        float vl = std::max(1e-6f, length(v));
        out.UVs[i * 2 + 0] = 0.5f + std::atan2(v.z / vl, v.x / vl) / (2.0f * 3.14159265f);
        out.UVs[i * 2 + 1] = 0.5f - std::asin(std::clamp(v.y / vl, -1.0f, 1.0f)) / 3.14159265f;
    }

    out.BaseColorFactor = glm::vec4(0.68f, 0.88f, 0.98f, 1.0f);
    out.MetallicFactor = 0.15f;
    out.RoughnessFactor = 0.18f;
    out.Valid = !out.Indices.empty();
    return out;
}

} // namespace brians_engine::ddg
