#pragma once
#include "AssetGenPanel.hpp"
#include "../ECS/Scene.hpp"
#include "../ECS/Components.hpp"
#include "../Serialization/GLBAssetLoader.hpp"
#include "../Renderer/ViewportRenderer.hpp"
#include <filesystem>
#include <iostream>

namespace BGE {

inline void SetupAndRenderAssetGenPanel(AssetGenPanel& panel, Scene& activeScene, ViewportRenderer& viewportRenderer) {
    static bool initialized = false;
    if (!initialized) {
        initialized = true;
        panel.OnAssetReady = [&activeScene, &viewportRenderer](const std::string& glbPath, bool autoRigged) {
            std::string assetName = std::filesystem::path(glbPath).stem().string();
            auto e = activeScene.CreateEntity(assetName);
            auto& mc = activeScene.Registry().emplace<MeshRendererComponent>(e);
            mc.AssetPath = glbPath;

            auto mesh = GLBAssetLoader::LoadGLTFOrGLB(glbPath);
            if (mesh.Valid) {
                mc.Loaded = true;
                mc.BaseColor = mesh.BaseColorFactor;
                mc.Metallic = mesh.MetallicFactor;
                mc.Roughness = mesh.RoughnessFactor;
                mc.VertexCount = static_cast<uint32_t>(mesh.Positions.size() / 3);
                mc.IndexCount = static_cast<uint32_t>(mesh.Indices.size());
                mc.HasAlbedoTex = mesh.AlbedoTexture.Valid;
                mc.HasNormalTex = mesh.NormalTexture.Valid;
                mc.HasSkin = mesh.Skeleton.HasSkin || autoRigged;
                viewportRenderer.UploadMeshForEntity(static_cast<uint32_t>(e), mesh);
                if (mc.HasSkin) {
                    activeScene.Registry().get_or_emplace<AnimatorComponent>(e);
                }
                std::cout << "[AssetGenPanel] Spawned & uploaded GPU mesh '" << assetName << "' (" << mc.VertexCount << " verts)\n";
            } else {
                std::cerr << "[AssetGenPanel] Failed to parse generated GLB: " << glbPath << "\n";
            }
        };
    }
    panel.OnImGuiRender();
}

} // namespace BGE
