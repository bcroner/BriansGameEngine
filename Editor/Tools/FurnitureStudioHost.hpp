#pragma once
#include "FurnitureStudio.hpp"
#include "Editor/Panels/FurnishingsPanel.hpp"
#include "ECS/Components.hpp"
#include "ECS/Scene.hpp"
#include "Renderer/ViewportRenderer.hpp"
#include "Serialization/GLBAssetLoader.hpp"
#include <filesystem>
#include <mutex>
#include <string>

namespace BGE {

// Connects the BriansFurnishings Furniture Studio to the open scene.
class FurnitureStudioHost {
public:
    FurnitureStudioHost(Scene& scene, ViewportRenderer& renderer, FurnishingsPanel& room, entt::entity& selection) {
        studio_.init();
        host_.updateInScene = [&scene, &renderer](const std::string& glb) {
            const std::string asset = AssetName(glb);
            int copies = 0;
            MeshData mesh;
            for (auto e : scene.Registry().view<MeshRendererComponent>()) {
                if (scene.Registry().get<MeshRendererComponent>(e).AssetPath != asset) continue;
                if (!copies++) mesh = GLBAssetLoader::LoadGLTFOrGLB(glb);
                renderer.UploadMeshForEntity(static_cast<uint32_t>(e), mesh);
            }
            return copies;
        };
        host_.addToScene = [&scene, &renderer, &selection](const std::string& glb, const std::string& name) -> std::string {
            MeshData mesh = GLBAssetLoader::LoadGLTFOrGLB(glb);
            if (!mesh.Valid) return "";
            // Stand it on the floor where the editor's camera is looking.
            glm::vec3 eye = renderer.GetCameraPosition(), look = renderer.GetCameraForward();
            float reach = look.y < -0.05f ? glm::clamp(-eye.y / look.y, 1.5f, 7.0f) : 5.0f;
            glm::vec3 spot = eye + look * reach;
            auto entity = scene.CreateEntity(name);
            {
                std::lock_guard<std::mutex> lock(scene.Mutex());
                auto& reg = scene.Registry();
                reg.get<TransformComponent>(entity).Position = {spot.x, 0.0f, spot.z};
                auto& mc = reg.emplace<MeshRendererComponent>(entity);
                mc.AssetPath = AssetName(glb);
                mc.Loaded = true;
                mc.BaseColor = mesh.BaseColorFactor;
                mc.Metallic = mesh.MetallicFactor;
                mc.Roughness = mesh.RoughnessFactor;
                mc.HasAlbedoTex = mesh.AlbedoTexture.Valid;
                mc.VertexCount = static_cast<uint32_t>(mesh.Positions.size() / 3);
                mc.IndexCount = static_cast<uint32_t>(mesh.Indices.size());
            }
            renderer.UploadMeshForEntity(static_cast<uint32_t>(entity), mesh);
            selection = entity;
            return name + " is in the scene, ready to place";
        };
        host_.placeInRoom = [&scene, &renderer, &room](const std::string& json) { return room.PlaceDesign(json, scene, renderer); };
    }

    void Open(const std::string& file = "") {
        studio_.open();
        if (!file.empty()) studio_.openDesign(file);
    }
    bool IsOpen() const { return studio_.isOpen(); }
    void Draw() { studio_.draw(host_); }

private:
    // Relative to the project folder when possible, so a saved scene can move with it.
    static std::string AssetName(const std::string& path) {
        std::error_code ec;
        auto relative = std::filesystem::relative(path, ec);
        if (ec || relative.empty() || *relative.begin() == "..") return path;
        return relative.generic_string();
    }

    BriansFurnishings::Studio::FurnitureStudio studio_;
    BriansFurnishings::Studio::Host host_;
};

} // namespace BGE
