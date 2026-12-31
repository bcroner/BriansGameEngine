#pragma once
// Drop-in C++20 DDG + BriansDB (.bdb) Scene Runtime for bcroner/BriansGameEngine
// Loads BDB1 DDG archives exported by BriansAssetGenerator / BWGF3DModelingTool
// and evaluates curvature-aware ray differentials & Walk-on-Spheres (WoS) boundary distances.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace brians_engine::ddg {

struct Vec3f {
    float x = 0.0f, y = 0.0f, z = 0.0f;
    Vec3f operator+(const Vec3f& o) const noexcept { return {x + o.x, y + o.y, z + o.z}; }
    Vec3f operator-(const Vec3f& o) const noexcept { return {x - o.x, y - o.y, z - o.z}; }
    Vec3f operator*(float s) const noexcept        { return {x * s, y * s, z * s}; }
};

inline float dot(Vec3f a, Vec3f b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3f cross(Vec3f a, Vec3f b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length(Vec3f v) noexcept { return std::sqrt(dot(v, v)); }

struct CotanEdge {
    uint32_t u;
    uint32_t v;
    float    weight;
};

#pragma pack(push, 1)
struct BdbDdgHeader {
    uint32_t magic;        // 0x31424442 ("BDB1")
    uint16_t stream_type;  // 0x0044 (STREAM_TYPE_DDG_MANIFOLD)
    uint16_t flags;
    uint32_t vertex_count;
    uint32_t face_count;
    uint32_t edge_count;
    float    bbox_min[3];
    float    bbox_max[3];
};
#pragma pack(pop)

static_assert(sizeof(BdbDdgHeader) == 44, "BdbDdgHeader must match 44-byte BriansDB layout");

struct LoadedDdgMesh {
    std::vector<Vec3f>                   vertices;
    std::vector<std::array<uint32_t, 3>> faces;
    std::vector<CotanEdge>               cotan_edges;
    std::vector<float>                   mean_curvature;
    std::vector<uint8_t>                 atomic_numbers;
    Vec3f                                bbox_min{};
    Vec3f                                bbox_max{};
};

class DdgSceneRuntime {
public:
    static constexpr uint32_t BDB_MAGIC = 0x31424442u;
    static constexpr uint16_t DDG_TYPE  = 0x0044u;
    static constexpr uint16_t RAW_MESH_TYPE = 0x0001u;   // 20-byte header, absolute positions, triangle indices
    static constexpr size_t   RAW_HEADER_BYTES = 20;

    [[nodiscard]] static LoadedDdgMesh load_raw_mesh(const std::vector<uint8_t>& blob, const BdbDdgHeader& hdr) {
        LoadedDdgMesh mesh;
        mesh.vertices.resize(hdr.vertex_count);
        mesh.faces.resize(hdr.face_count);
        const size_t vertex_bytes = mesh.vertices.size() * sizeof(Vec3f);
        std::memcpy(mesh.vertices.data(), blob.data() + RAW_HEADER_BYTES, vertex_bytes);
        std::memcpy(mesh.faces.data(), blob.data() + RAW_HEADER_BYTES + vertex_bytes, mesh.faces.size() * sizeof(mesh.faces[0]));
        drop_bad_faces(mesh);
        if (!mesh.vertices.empty()) mesh.bbox_min = mesh.bbox_max = mesh.vertices[0];
        for (const auto& v : mesh.vertices) {
            mesh.bbox_min = {std::min(mesh.bbox_min.x, v.x), std::min(mesh.bbox_min.y, v.y), std::min(mesh.bbox_min.z, v.z)};
            mesh.bbox_max = {std::max(mesh.bbox_max.x, v.x), std::max(mesh.bbox_max.y, v.y), std::max(mesh.bbox_max.z, v.z)};
        }
        mesh.mean_curvature.assign(mesh.vertices.size(), 0.0f);
        return mesh;
    }

    static void drop_bad_faces(LoadedDdgMesh& mesh) {
        const auto n = static_cast<uint32_t>(mesh.vertices.size());
        std::erase_if(mesh.faces, [n](const auto& f) { return f[0] >= n || f[1] >= n || f[2] >= n; });
    }

    [[nodiscard]] static LoadedDdgMesh load_from_bytes(const std::vector<uint8_t>& blob) {
        if (blob.size() < sizeof(BdbDdgHeader)) {
            throw std::runtime_error("BDB1 DDG buffer smaller than 44-byte header");
        }
        BdbDdgHeader hdr{};
        std::memcpy(&hdr, blob.data(), sizeof(BdbDdgHeader));
        // Counts come from the file, so check them against its size before allocating anything.
        const bool raw = hdr.magic == BDB_MAGIC && hdr.stream_type == RAW_MESH_TYPE;
        const uint64_t need = (raw ? RAW_HEADER_BYTES : sizeof(BdbDdgHeader)) + 12ull * hdr.vertex_count + 12ull * hdr.face_count
                            + (raw ? 0ull : 12ull * hdr.edge_count);
        if ((raw || hdr.stream_type == DDG_TYPE) && need > blob.size()) throw std::runtime_error("Truncated BDB1 data");
        if (raw) return load_raw_mesh(blob, hdr);
        if (hdr.magic != BDB_MAGIC || hdr.stream_type != DDG_TYPE) {
            throw std::runtime_error("Invalid BDB1 DDG magic or stream_type");
        }

        size_t off = sizeof(BdbDdgHeader);
        auto read_pod = [&blob, &off](auto& dst) {
            if (off + sizeof(dst) > blob.size()) throw std::runtime_error("Truncated BDB1 DDG data");
            std::memcpy(&dst, blob.data() + off, sizeof(dst));
            off += sizeof(dst);
        };

        LoadedDdgMesh mesh;
        mesh.bbox_min = {hdr.bbox_min[0], hdr.bbox_min[1], hdr.bbox_min[2]};
        mesh.bbox_max = {hdr.bbox_max[0], hdr.bbox_max[1], hdr.bbox_max[2]};
        mesh.vertices.resize(hdr.vertex_count);

        Vec3f acc{};
        for (uint32_t i = 0; i < hdr.vertex_count; ++i) {
            Vec3f delta{};
            read_pod(delta);
            acc = acc + delta;
            mesh.vertices[i] = acc;
        }

        mesh.faces.resize(hdr.face_count);
        for (uint32_t i = 0; i < hdr.face_count; ++i) {
            read_pod(mesh.faces[i]);
        }
        drop_bad_faces(mesh);

        mesh.cotan_edges.resize(hdr.edge_count);
        for (uint32_t i = 0; i < hdr.edge_count; ++i) {
            read_pod(mesh.cotan_edges[i]);
        }

        if ((hdr.flags & 0x0004u) != 0 && off + hdr.vertex_count <= blob.size()) {
            mesh.atomic_numbers.resize(hdr.vertex_count);
            std::memcpy(mesh.atomic_numbers.data(), blob.data() + off, hdr.vertex_count);
            off += hdr.vertex_count;
        }

        // If BDB1 archive omits precomputed cotan edges (edge_count == 0), derive them on the fly from faces
        if (mesh.cotan_edges.empty() && !mesh.faces.empty()) {
            for (const auto& f : mesh.faces) {
                const uint32_t ids[3] = {f[0], f[1], f[2]};
                for (int k = 0; k < 3; ++k) {
                    uint32_t u = ids[k], v = ids[(k + 1) % 3], w = ids[(k + 2) % 3];
                    if (u >= hdr.vertex_count || v >= hdr.vertex_count || w >= hdr.vertex_count) continue;
                    Vec3f e1 = mesh.vertices[u] - mesh.vertices[w];
                    Vec3f e2 = mesh.vertices[v] - mesh.vertices[w];
                    float area2 = std::max(1e-6f, length(cross(e1, e2)));
                    float cot_w = std::max(0.0f, dot(e1, e2) / area2);
                    mesh.cotan_edges.push_back(CotanEdge{u, v, 0.5f * cot_w});
                }
            }
        }

        // Reconstruct discrete mean curvature ||L * X|| / (2 * A_i) from stored cotan weights
        std::vector<float> dual_areas(hdr.vertex_count, 0.0f);
        for (const auto& f : mesh.faces) {
            Vec3f p0 = mesh.vertices[f[0]], p1 = mesh.vertices[f[1]], p2 = mesh.vertices[f[2]];
            float area = 0.5f * length(cross(p1 - p0, p2 - p0));
            for (int k = 0; k < 3; ++k) dual_areas[f[k]] += area / 3.0f;
        }

        std::vector<Vec3f> lap_x(hdr.vertex_count, Vec3f{});
        for (const auto& e : mesh.cotan_edges) {
            if (e.u < hdr.vertex_count && e.v < hdr.vertex_count) {
                Vec3f diff = mesh.vertices[e.v] - mesh.vertices[e.u];
                lap_x[e.u] = lap_x[e.u] + (diff * e.weight);
                lap_x[e.v] = lap_x[e.v] - (diff * e.weight);
            }
        }

        mesh.mean_curvature.resize(hdr.vertex_count, 0.0f);
        for (uint32_t i = 0; i < hdr.vertex_count; ++i) {
            mesh.mean_curvature[i] = length(lap_x[i]) / (2.0f * std::max(1e-6f, dual_areas[i]));
        }
        return mesh;
    }

    [[nodiscard]] static LoadedDdgMesh load_from_file(const std::string& bdb_path) {
        std::ifstream ifs(bdb_path, std::ios::binary | std::ios::ate);
        if (!ifs) throw std::runtime_error("Cannot open .bdb file: " + bdb_path);
        std::streamsize sz = ifs.tellg();
        ifs.seekg(0, std::ios::beg);
        std::vector<uint8_t> buf(static_cast<size_t>(sz));
        if (!ifs.read(reinterpret_cast<char*>(buf.data()), sz)) {
            throw std::runtime_error("Failed reading .bdb file: " + bdb_path);
        }
        return load_from_bytes(buf);
    }

    // Curvature-aware ray differential footprint spread for mipmap/glossy roughness selection
    [[nodiscard]] static float evaluate_ray_differential(
        const LoadedDdgMesh& mesh,
        uint32_t hit_vertex,
        float incoming_footprint,
        float hit_distance) noexcept
    {
        float k = (hit_vertex < mesh.mean_curvature.size()) ? mesh.mean_curvature[hit_vertex] : 0.0f;
        return incoming_footprint + hit_distance * (0.015f + 0.5f * k);
    }

    // Monte Carlo Walk-on-Spheres (WoS) largest-inscribed-sphere radius query
    [[nodiscard]] static float walk_on_spheres_radius(const LoadedDdgMesh& mesh, Vec3f pt) noexcept {
        float min_r = 1e9f;
        for (const auto& v : mesh.vertices) {
            float d = length(pt - v);
            if (d < min_r) min_r = d;
        }
        return (min_r < 1e8f) ? min_r : 0.0f;
    }
};

} // namespace brians_engine::ddg
