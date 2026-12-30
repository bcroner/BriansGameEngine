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

    // Normalize & center crystal manifold so it sits cleanly in front of the viewport camera
    Vec3f bmin{1e9f, 1e9f, 1e9f}, bmax{-1e9f, -1e9f, -1e9f};
    for (const auto& v : ddg.vertices) {
        bmin.x = std::min(bmin.x, v.x); bmin.y = std::min(bmin.y, v.y); bmin.z = std::min(bmin.z, v.z);
        bmax.x = std::max(bmax.x, v.x); bmax.y = std::max(bmax.y, v.y); bmax.z = std::max(bmax.z, v.z);
    }
    Vec3f center = (bmin + bmax) * 0.5f;
    float extent = std::max({bmax.x - bmin.x, bmax.y - bmin.y, bmax.z - bmin.z, 1e-4f});
    float norm_scale = 2.5f / extent;

    std::vector<Vec3f> norm_verts(ddg.vertices.size());
    for (size_t i = 0; i < ddg.vertices.size(); ++i) {
        norm_verts[i] = (ddg.vertices[i] - center) * norm_scale;
    }

    // Emit flat-shaded double-sided triangles so thin 2D sheets (CdI2) & polyhedra (ZnCl2, HgCl2)
    // render crisply from every angle even with GL_CULL_FACE enabled.
    uint32_t v_cursor = 0;
    for (const auto& f : ddg.faces) {
        if (f[0] >= norm_verts.size() || f[1] >= norm_verts.size() || f[2] >= norm_verts.size()) continue;
        const Vec3f p0 = norm_verts[f[0]];
        const Vec3f p1 = norm_verts[f[1]];
        const Vec3f p2 = norm_verts[f[2]];
        Vec3f fn = cross(p1 - p0, p2 - p0);
        float nl = length(fn);
        if (nl < 1e-7f) continue;
        fn = fn * (1.0f / nl);

        auto emit_tri = [&](Vec3f a, Vec3f b, Vec3f c, Vec3f n) {
            const Vec3f pts[3] = {a, b, c};
            for (int k = 0; k < 3; ++k) {
                out.Positions.push_back(pts[k].x);
                out.Positions.push_back(pts[k].y);
                out.Positions.push_back(pts[k].z);
                out.Normals.push_back(n.x);
                out.Normals.push_back(n.y);
                out.Normals.push_back(n.z);
                out.UVs.push_back(0.5f + 0.5f * pts[k].x);
                out.UVs.push_back(0.5f + 0.5f * pts[k].y);
                out.Indices.push_back(v_cursor++);
            }
        };
        emit_tri(p0, p1, p2, fn);
        emit_tri(p0, p2, p1, fn * -1.0f);
    }

    out.BaseColorFactor = glm::vec4(0.35f, 0.85f, 1.0f, 1.0f);
    out.MetallicFactor = 0.25f;
    out.RoughnessFactor = 0.15f;
    out.Valid = !out.Indices.empty();
    return out;
}

} // namespace brians_engine::ddg
