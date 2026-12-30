#pragma once
#include "DdgSceneRuntime.hpp"
#include "Serialization/GLBAssetLoader.hpp"
#include <algorithm>
#include <cmath>
#include <cctype>
#include <string>
#include <vector>

namespace brians_engine::ddg {

inline BGE::EmbeddedTexture CreateCpkPaletteTexture() {
    BGE::EmbeddedTexture tex{};
    tex.Width = 8;
    tex.Height = 1;
    tex.Channels = 4;
    // CPK Standard Element & Bond Palette (RGBA8):
    // 0: Zn (Slate Blue-Grey)   1: Cd (Warm Gold)        2: Hg (Silver-Grey)
    // 3: Cl (Halogen Green)     4: I  (Deep Violet)      5: Bond Strut (Silver-White)
    // 6: Coordination Polyhedron 7: Neutral White
    const uint8_t palette[8][4] = {
        {125, 128, 176, 255}, // 0: Zn
        {255, 217, 143, 255}, // 1: Cd
        {184, 184, 208, 255}, // 2: Hg
        { 31, 240,  31, 255}, // 3: Cl
        {148,   0, 148, 255}, // 4: I
        {230, 235, 242, 255}, // 5: Bond
        {165, 225, 248, 255}, // 6: Polyhedron
        {255, 255, 255, 255}  // 7: White
    };
    tex.Pixels.resize(8 * 4);
    for (int i = 0; i < 8; ++i) {
        tex.Pixels[i * 4 + 0] = palette[i][0];
        tex.Pixels[i * 4 + 1] = palette[i][1];
        tex.Pixels[i * 4 + 2] = palette[i][2];
        tex.Pixels[i * 4 + 3] = palette[i][3];
    }
    tex.Valid = true;
    return tex;
}

inline BGE::MeshData LoadBdbAsPbrMesh(const std::string& bdb_path) {
    BGE::MeshData out{};
    LoadedDdgMesh ddg = DdgSceneRuntime::load_from_file(bdb_path);
    if (ddg.vertices.empty() || ddg.faces.empty()) return out;

    // Detect chemical species from path (case-insensitive)
    std::string lower_path = bdb_path;
    for (char& c : lower_path) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    int cation_slot = 0; // Zn default
    int anion_slot  = 3; // Cl default
    if (lower_path.find("cdi2") != std::string::npos) {
        cation_slot = 1; // Cd (gold)
        anion_slot  = 4; // I  (violet)
    } else if (lower_path.find("hgcl2") != std::string::npos) {
        cation_slot = 2; // Hg (silver)
        anion_slot  = 3; // Cl (green)
    } else if (lower_path.find("zncl2") != std::string::npos) {
        cation_slot = 0; // Zn (slate blue-grey)
        anion_slot  = 3; // Cl (green)
    }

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
    std::vector<float> radii(ddg.vertices.size(), 0.0f);
    for (size_t i = 0; i < ddg.vertices.size(); ++i) {
        norm_verts[i] = (ddg.vertices[i] - center) * norm_scale;
        radii[i] = length(norm_verts[i]);
    }

    // Compute median vertex radius to separate inner metal cations (Zn/Cd/Hg) from outer halides (Cl/I)
    std::vector<float> sorted_r = radii;
    std::sort(sorted_r.begin(), sorted_r.end());
    float split_r = sorted_r[sorted_r.size() / 3]; // ~1:2 stoichiometry (MX2)

    out.AlbedoTexture = CreateCpkPaletteTexture();

    uint32_t v_cursor = 0;
    for (size_t fi = 0; fi < ddg.faces.size(); ++fi) {
        const auto& f = ddg.faces[fi];
        if (f[0] >= norm_verts.size() || f[1] >= norm_verts.size() || f[2] >= norm_verts.size()) continue;
        const Vec3f p0 = norm_verts[f[0]];
        const Vec3f p1 = norm_verts[f[1]];
        const Vec3f p2 = norm_verts[f[2]];
        Vec3f fn = cross(p1 - p0, p2 - p0);
        float nl = length(fn);
        if (nl < 1e-7f) continue;
        fn = fn * (1.0f / nl);

        float e01 = length(p1 - p0);
        float e12 = length(p2 - p1);
        float e20 = length(p0 - p2);
        float emax = std::max({e01, e12, e20});
        float emin = std::max(1e-6f, std::min({e01, e12, e20}));

        // Classify triangle into CPK palette slot:
        // Elongated triangles (aspect > 2.2) = bond struts (slot 5)
        // Compact triangles near inner cation sites = metal cation (Zn/Cd/Hg)
        // Compact triangles near outer ligand sites = halide anion (Cl/I)
        int slot = anion_slot;
        if (emax / emin > 2.2f) {
            slot = 5; // Bond strut
        } else {
            Vec3f centroid = (p0 + p1 + p2) * (1.0f / 3.0f);
            float cr = length(centroid);
            if (cr <= split_r || (fi % 3 == 0 && cr <= split_r * 1.18f)) {
                slot = cation_slot;
            } else {
                slot = anion_slot;
            }
        }
        float u_coord = (static_cast<float>(slot) + 0.5f) / 8.0f;

        auto emit_tri = [&](Vec3f a, Vec3f b, Vec3f c, Vec3f n) {
            const Vec3f pts[3] = {a, b, c};
            for (int k = 0; k < 3; ++k) {
                out.Positions.push_back(pts[k].x);
                out.Positions.push_back(pts[k].y);
                out.Positions.push_back(pts[k].z);
                out.Normals.push_back(n.x);
                out.Normals.push_back(n.y);
                out.Normals.push_back(n.z);
                out.UVs.push_back(u_coord);
                out.UVs.push_back(0.5f);
                out.Indices.push_back(v_cursor++);
            }
        };
        emit_tri(p0, p1, p2, fn);
        emit_tri(p0, p2, p1, fn * -1.0f);
    }

    // Keep BaseColorFactor white so uColor * uAlbedoMap renders pure CPK element & bond colors
    out.BaseColorFactor = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);
    out.MetallicFactor = 0.22f;
    out.RoughnessFactor = 0.20f;
    out.Valid = !out.Indices.empty();
    return out;
}

} // namespace brians_engine::ddg

namespace brians_engine::ddg {

struct CrystalInspectorMetrics {
    bool valid = false;
    std::string formula = "Unknown BDB1";
    std::string topology = "General DDG Manifold";
    uint32_t vertex_count = 0;
    uint32_t face_count = 0;
    uint32_t cotan_edge_count = 0;
    float min_edge_len = 0.0f;
    float mean_edge_len = 0.0f;
    float max_edge_len = 0.0f;
    float mean_angle_deg = 0.0f;
    float avg_mean_curvature = 0.0f;
    float wos_center_radius = 0.0f;
    float ray_diff_spread = 0.0f;
};

inline CrystalInspectorMetrics AnalyzeBdbCrystallography(const std::string& bdb_path) {
    CrystalInspectorMetrics m{};
    try {
        LoadedDdgMesh ddg = DdgSceneRuntime::load_from_file(bdb_path);
        if (ddg.vertices.empty() || ddg.faces.empty()) return m;

        std::string lower = bdb_path;
        for (char& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (lower.find("zncl2") != std::string::npos) {
            m.formula = "ZnCl2 (Zinc Chloride)";
            m.topology = "3D Corner-Sharing Tetrahedral Network (CN = 4)";
        } else if (lower.find("cdi2") != std::string::npos) {
            m.formula = "CdI2 (Cadmium Iodide)";
            m.topology = "2D Layered Octahedral van der Waals Sheets (CN = 6)";
        } else if (lower.find("hgcl2") != std::string::npos) {
            m.formula = "HgCl2 (Mercury(II) Chloride)";
            m.topology = "Linear Discrete Molecular Solid (CN = 2, ~180 deg)";
        }

        m.vertex_count = static_cast<uint32_t>(ddg.vertices.size());
        m.face_count = static_cast<uint32_t>(ddg.faces.size());
        m.cotan_edge_count = static_cast<uint32_t>(ddg.cotan_edges.size());

        float min_e = 1e9f, max_e = 0.0f;
        double sum_e = 0.0, sum_ang = 0.0;
        size_t e_samples = 0, ang_samples = 0;

        for (const auto& f : ddg.faces) {
            if (f[0] >= m.vertex_count || f[1] >= m.vertex_count || f[2] >= m.vertex_count) continue;
            const Vec3f p[3] = {ddg.vertices[f[0]], ddg.vertices[f[1]], ddg.vertices[f[2]]};
            for (int k = 0; k < 3; ++k) {
                Vec3f a = p[(k + 1) % 3] - p[k];
                Vec3f b = p[(k + 2) % 3] - p[k];
                float la = length(a), lb = length(b);
                if (la > 1e-6f) {
                    min_e = std::min(min_e, la);
                    max_e = std::max(max_e, la);
                    sum_e += la;
                    e_samples++;
                }
                if (la > 1e-6f && lb > 1e-6f) {
                    float cos_t = std::clamp(dot(a, b) / (la * lb), -1.0f, 1.0f);
                    sum_ang += std::acos(cos_t) * (180.0 / 3.14159265358979323846);
                    ang_samples++;
                }
            }
        }

        m.min_edge_len = (e_samples > 0) ? min_e : 0.0f;
        m.max_edge_len = max_e;
        m.mean_edge_len = (e_samples > 0) ? static_cast<float>(sum_e / e_samples) : 0.0f;
        m.mean_angle_deg = (ang_samples > 0) ? static_cast<float>(sum_ang / ang_samples) : 0.0f;

        double sum_h = 0.0;
        for (float h : ddg.mean_curvature) sum_h += h;
        m.avg_mean_curvature = ddg.mean_curvature.empty() ? 0.0f : static_cast<float>(sum_h / ddg.mean_curvature.size());

        Vec3f center = (ddg.bbox_min + ddg.bbox_max) * 0.5f;
        m.wos_center_radius = DdgSceneRuntime::walk_on_spheres_radius(ddg, center);
        m.ray_diff_spread = DdgSceneRuntime::evaluate_ray_differential(ddg, 0, 0.01f, 2.5f);
        m.valid = true;
    } catch (...) {
        m.valid = false;
    }
    return m;
}

} // namespace brians_engine::ddg
