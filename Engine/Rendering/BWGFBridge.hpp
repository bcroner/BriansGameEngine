#pragma once

#include <cstdint>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#ifdef BGE_HAS_BWGF
#include <bwgf/bwgf.hpp>
#include <bwgf/bwgf_ref_backend.hpp>
#include <bwgf/bwgf_scene3d.hpp>
#include <bwgf/bwgsl_compiler.hpp>
#endif

namespace BGE {

enum class RenderBackendMode : int {
    OpenGL = 0,
    BWGFRayTrace = 1,
    BWGFRaster = 2
};

class BWGFViewportBridge {
public:
    static BWGFViewportBridge& Instance() {
        static BWGFViewportBridge inst;
        return inst;
    }

    RenderBackendMode Mode = RenderBackendMode::OpenGL;

#ifdef BGE_HAS_BWGF
    BWGFViewportBridge() {
        backend_ = std::make_shared<bwgf::ref::ReferenceBackend>();
        device_.attach_backend(backend_);

        // Compile built-in DDG + BriansDB shader into BWGI bytecode
        const char* kDefaultShader = R"(
            @ddg_eval
            fn main(v: ddg_vertex, he: ddg_halfedge, bdb_mesh: u32) -> vec4 {
                let H: vec3 = ddg_mean_curvature(v, he);
                let K: f32 = ddg_gaussian_curvature(v);
                let albedo: vec4 = bdb_decode_texel(bdb_mesh, v.uv);
                // H and K are true pointwise curvatures (BWGFGraphics 0.6); squash them for display.
                let k = 0.5 + 0.5 * 0.15 * K / (1.0 + abs(0.15 * K));
                let ridge = saturate(0.2 * dot(H, v.normal) - 0.1);
                return vec4(albedo.xyz * (0.45 + 0.75 * k) + ridge * vec3(0.30, 0.16, 0.05), 1.0);
            }
        )";
        bwgf::compiler::Compiler compiler;
        auto bytecode = compiler.compile(kDefaultShader).serialize();

        bwgf::PipelineDesc pso_desc;
        pso_desc.kind = bwgf::PipelineKind::DDG;
        pso_desc.vertex_or_primary_ir = std::move(bytecode);
        pso_ = device_.create_pipeline(pso_desc);
        backend_->register_pipeline(*pso_);

        // Default procedural DDG icosphere until a .bdb/.obj asset is loaded
        auto default_mesh = bwgf::scene::HalfEdgeMesh::create_displaced_icosphere(3, 0.16f);
        active_tri_count_ = static_cast<uint32_t>(default_mesh.indices.size() / 3);
        active_mesh_ = device_.create_ddg_mesh({
            static_cast<uint32_t>(default_mesh.vertices.size()),
            static_cast<uint32_t>(default_mesh.halfedges.size()),
            active_tri_count_,
            true, "DefaultDDGSphere"
        });
        backend_->register_scene_mesh(active_mesh_, std::move(default_mesh));
    }

    bwgf::ResourceHandle LoadBdbOrObjMesh(const std::string& path) {
        bwgf::scene::HalfEdgeMesh mesh = (path.ends_with(".bdb"))
            ? bwgf::scene::HalfEdgeMesh::load_bdb(path)
            : bwgf::scene::HalfEdgeMesh::load_obj(path);

        active_tri_count_ = static_cast<uint32_t>(mesh.indices.size() / 3);
        active_mesh_ = device_.create_ddg_mesh({
            static_cast<uint32_t>(mesh.vertices.size()),
            static_cast<uint32_t>(mesh.halfedges.size()),
            active_tri_count_,
            path.ends_with(".bdb"),
            path
        });
        backend_->register_scene_mesh(active_mesh_, std::move(mesh));
        last_loaded_bdb_ = path;
        std::cout << "[BWGFBridge] Loaded DDG/BVH mesh from: " << path
                  << " (" << active_tri_count_ << " tris)\n";
        return active_mesh_;
    }

    // Renders current scene using BWGF RayTrace or BWGF Raster and returns RGBA8 pixel buffer
    const std::vector<uint8_t>& RenderFrameRGBA8(
        uint32_t width, uint32_t height,
        float cam_x, float cam_y, float cam_z,
        float target_x, float target_y, float target_z
    ) {
        // Cap software reference resolution for smooth interactive framerate
        uint32_t rw = width > 480 ? 480 : (width < 64 ? 64 : width);
        uint32_t rh = height > 360 ? 360 : (height < 64 ? 64 : height);
        out_width_ = rw;
        out_height_ = rh;

        if (rt_handle_ == bwgf::INVALID_HANDLE || rt_w_ != rw || rt_h_ != rh) {
            rt_w_ = rw;
            rt_h_ = rh;
            rt_handle_ = device_.create_texture({
                rw, rh, 1, 1, bwgf::PixelFormat::RGBA8_UNORM,
                bwgf::ResourceState::RenderTarget, "BWGFViewportRT"
            });
            backend_->register_render_target(rt_handle_, rw, rh);
        }

        bwgf::scene::Camera cam;
        cam.position = {cam_x, cam_y, cam_z};
        cam.target = {target_x, target_y, target_z};
        cam.fov_y_deg = 60.0f;
        backend_->set_camera(cam);

        auto cmd = device_.create_command_list(
            Mode == RenderBackendMode::BWGFRayTrace ? bwgf::QueueType::RayTrace : bwgf::QueueType::Graphics
        );
        cmd->begin_render_pass(rt_handle_, bwgf::INVALID_HANDLE, 0.04f, 0.05f, 0.09f, 1.0f);
        cmd->set_pipeline(*pso_);
        if (Mode == RenderBackendMode::BWGFRayTrace) {
            cmd->dispatch_rays(active_mesh_, rw, rh, 1);
        } else {
            cmd->bind_resource(0, active_mesh_);
            cmd->draw_indexed(active_tri_count_ * 3);
        }
        cmd->end_render_pass();
        cmd->close();

        const bwgf::CommandList* lists[] = {cmd.get()};
        device_.submit(cmd->queue_type(), lists);
        device_.wait_idle();

        const auto* rt = backend_->get_render_target(rt_handle_);
        rgba8_buffer_.resize(static_cast<size_t>(rw) * rh * 4);
        if (rt) {
            for (size_t i = 0; i < rt->pixels.size(); ++i) {
                const auto& p = rt->pixels[i];
                auto clamp_u8 = [](float c) -> uint8_t {
                    float v = c < 0.0f ? 0.0f : (c > 1.0f ? 1.0f : c);
                    return static_cast<uint8_t>(v * 255.0f + 0.5f);
                };
                rgba8_buffer_[i * 4 + 0] = clamp_u8(p.x);
                rgba8_buffer_[i * 4 + 1] = clamp_u8(p.y);
                rgba8_buffer_[i * 4 + 2] = clamp_u8(p.z);
                rgba8_buffer_[i * 4 + 3] = 255;
            }
        }
        return rgba8_buffer_;
    }

    uint32_t LastRenderWidth() const noexcept { return out_width_; }
    uint32_t LastRenderHeight() const noexcept { return out_height_; }
    const std::string& LastLoadedBdb() const noexcept { return last_loaded_bdb_; }

private:
    bwgf::Device device_;
    std::shared_ptr<bwgf::ref::ReferenceBackend> backend_;
    std::shared_ptr<bwgf::PipelineState> pso_;
    bwgf::ResourceHandle active_mesh_{bwgf::INVALID_HANDLE};
    uint32_t active_tri_count_{0};
    bwgf::ResourceHandle rt_handle_{bwgf::INVALID_HANDLE};
    uint32_t rt_w_{0}, rt_h_{0};
    uint32_t out_width_{0}, out_height_{0};
    std::vector<uint8_t> rgba8_buffer_;
    std::string last_loaded_bdb_;
#else
    void LoadBdbOrObjMesh(const std::string&) {}
#endif
};

} // namespace BGE
