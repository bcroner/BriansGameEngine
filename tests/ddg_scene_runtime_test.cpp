#include "generative_bridge/DdgSceneRuntime.hpp"
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <iostream>

int main() {
    using namespace brians_engine::ddg;

    // Generate a real .bdb file using BriansAssetGenerator's Python exporter and load it in C++20
    const char* py_cmd =
        "python3 -c 'import sys; sys.path.insert(0, \"../BriansAssetGenerator\"); "
        "from bag.ddg_exporter import compute_ddg_manifold, export_ddg_to_bdb; "
        "m = compute_ddg_manifold([(1,1,1),(1,-1,-1),(-1,1,-1),(-1,-1,1)], [(0,1,2),(0,2,3),(0,3,1),(1,3,2)]); "
        "export_ddg_to_bdb(m, \"/tmp/bag_ddg_roundtrip.bdb\")'";

    int rc = std::system(py_cmd);
    assert(rc == 0);

    LoadedDdgMesh mesh = DdgSceneRuntime::load_from_file("/tmp/bag_ddg_roundtrip.bdb");
    assert(mesh.vertices.size() == 4);
    assert(mesh.faces.size() == 4);
    assert(mesh.cotan_edges.size() == 6);
    assert(mesh.mean_curvature[0] > 0.0f);

    float spread = DdgSceneRuntime::evaluate_ray_differential(mesh, 0, 0.02f, 3.0f);
    assert(spread > 0.06f);

    float wos_r = DdgSceneRuntime::walk_on_spheres_radius(mesh, {0.0f, 0.0f, 0.0f});
    assert(std::fabs(wos_r - std::sqrt(3.0f)) < 0.01f);

    std::remove("/tmp/bag_ddg_roundtrip.bdb");
    std::cout << "[PASS] DdgSceneRuntime: Cross-repo BriansAssetGenerator (.bdb) -> BriansGameEngine DDG & WoS verified.\n";
    return 0;
}
