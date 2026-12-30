#pragma once
#include "BriansFurnishingsCAPI.h"
#include "ECS/Scene.hpp"
#include "ECS/Components.hpp"
#include "Serialization/GLBAssetLoader.hpp"
#include "Renderer/ViewportRenderer.hpp"
#include "imgui.h"
#include <vector>
#include <string>
#include <array>
#include <cstdio>
#include <cmath>

namespace BGE {

struct EditorFurnishingItem {
    int32_t bfEntityId = -1;
    std::string sku;
    std::string name;
    BF_AssetCategory category = BF_CAT_FURNITURE;
    BF_MaterialType material = BF_MAT_SOLID_WALNUT;
    BF_InstallerDispatch installer = BF_INSTALL_GRAB_A_BOT;
    float posCm[3] = {0.0f, 0.0f, 0.0f};
    float dimsCm[3] = {100.0f, 60.0f, 90.0f};
    float rotationDeg = 0.0f;
    float clearanceCm = 60.0f;
};

class FurnishingsPanel {
public:
    FurnishingsPanel() {
        room_ = bf_room_create("BGE Interior Wing", roomDimsCm_[0], roomDimsCm_[1], roomDimsCm_[2]);
        loadDefaultKitchenBathPreset();
    }

    ~FurnishingsPanel() {
        for (BF_SnapshotHandle s : undoStack_) bf_room_free_snapshot(s);
        if (room_) bf_room_destroy(room_);
    }

    void OnImGuiRender(Scene& activeScene, ViewportRenderer& viewportRenderer) {
        if (!initialSyncDone_) {
            initialSyncDone_ = true;
            syncToViewport(activeScene, viewportRenderer);
        }

        if (!ImGui::Begin("BriansFurnishings CAD")) {
            ImGui::End();
            return;
        }

        ImGui::Text("Parametric Interior Engineering & MEP Dispatch");
        ImGui::Separator();

        // Preset / File I/O Bar
        if (ImGui::Button("Reset Kitchen & Bath")) {
            pushUndo();
            if (room_) bf_room_destroy(room_);
            items_.clear();
            selectedIdx_ = -1;
            room_ = bf_room_create("BGE Interior Wing", roomDimsCm_[0], roomDimsCm_[1], roomDimsCm_[2]);
            loadDefaultKitchenBathPreset();
            syncToViewport(activeScene, viewportRenderer);
        }
        ImGui::SameLine();
        if (ImGui::Button("Undo") && !undoStack_.empty()) {
            BF_SnapshotHandle snap = undoStack_.back();
            undoStack_.pop_back();
            bf_room_restore_snapshot(room_, snap);
            bf_room_free_snapshot(snap);
            if (!undoItemsStack_.empty()) {
                items_ = std::move(undoItemsStack_.back());
                undoItemsStack_.pop_back();
            }
            selectedIdx_ = -1;
            syncToViewport(activeScene, viewportRenderer);
        }
        ImGui::SameLine();
        if (ImGui::Button("Export .bdb")) {
            if (bf_room_export_bdb(room_, "bge_interior_layout.bdb", 1)) {
                snprintf(statusMsg_, sizeof(statusMsg_), "Saved IGDC-compressed bge_interior_layout.bdb");
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Export .obj")) {
            if (bf_room_export_obj(room_, "bge_interior_layout.obj")) {
                snprintf(statusMsg_, sizeof(statusMsg_), "Exported bge_interior_layout.obj");
            }
        }

        // Quick Add Parametric Fixture
        ImGui::Separator();
        ImGui::Text("Add Parametric Fixture:");
        if (ImGui::Button("+ Walnut Island")) {
            addItem("BF-FRN-710", "Cantilevered Prep Island", BF_CAT_FURNITURE, BF_MAT_SOLID_WALNUT,
                    BF_INSTALL_GRAB_A_BOT, 220.0f, 0.0f, 210.0f, 240.0f, 100.0f, 91.5f, 0.0f, 90.0f,
                    0, 0, 0, 0.0);
            syncToViewport(activeScene, viewportRenderer);
        }
        ImGui::SameLine();
        if (ImGui::Button("+ Brass Basin")) {
            addItem("BF-PLM-404", "CNC Integrated Basin & Faucet", BF_CAT_PLUMBING, BF_MAT_BRUSHED_BRASS,
                    BF_INSTALL_BRIANS_TRADES, 180.0f, 88.0f, 30.0f, 84.0f, 56.0f, 25.0f, 0.0f, 60.0f,
                    1, 1, 120, 2.0);
            syncToViewport(activeScene, viewportRenderer);
        }
        ImGui::SameLine();
        if (ImGui::Button("+ Smart Fridge")) {
            addItem("BF-APP-901", "Dual-Zone Smart Refrigerator", BF_CAT_APPLIANCE, BF_MAT_STAINLESS_STEEL,
                    BF_INSTALL_HYBRID, 50.0f, 0.0f, 30.0f, 91.4f, 61.0f, 213.4f, 0.0f, 80.0f,
                    1, 0, 120, 15.0);
            syncToViewport(activeScene, viewportRenderer);
        }

        // Placed Entities List
        ImGui::Separator();
        ImGui::Text("Placed Fixtures (%zu):", items_.size());
        for (size_t i = 0; i != items_.size(); ++i) {
            char label[128];
            snprintf(label, sizeof(label), "[%s] %s##bf_%zu", items_[i].sku.c_str(), items_[i].name.c_str(), i);
            if (ImGui::Selectable(label, selectedIdx_ == static_cast<int>(i))) {
                selectedIdx_ = static_cast<int>(i);
            }
        }

        // Selected Fixture Live Transform & Parametric Resize Inspector
        if (selectedIdx_ != -1 && static_cast<size_t>(selectedIdx_) != items_.size()) {
            EditorFurnishingItem& sel = items_[static_cast<size_t>(selectedIdx_)];
            ImGui::Separator();
            ImGui::Text("Inspector: %s", sel.name.c_str());

            bool changed = false;
            if (ImGui::DragFloat3("Position (cm)", sel.posCm, 2.0f, 0.0f, 650.0f)) changed = true;
            if (ImGui::DragFloat("Rotation (deg)", &sel.rotationDeg, 15.0f, 0.0f, 360.0f)) changed = true;
            if (ImGui::DragFloat3("CAD Dims W/D/H (cm)", sel.dimsCm, 1.0f, 10.0f, 400.0f)) changed = true;

            if (changed) {
                bf_room_update_entity_transform(room_, sel.bfEntityId, sel.posCm[0], sel.posCm[1], sel.posCm[2], sel.rotationDeg);
                bf_room_resize_entity(room_, sel.bfEntityId, sel.dimsCm[0], sel.dimsCm[1], sel.dimsCm[2]);
                syncToViewport(activeScene, viewportRenderer);
            }

            if (ImGui::Button("Remove Fixture")) {
                pushUndo();
                bf_room_remove_entity(room_, sel.bfEntityId);
                items_.erase(items_.begin() + selectedIdx_);
                selectedIdx_ = -1;
                syncToViewport(activeScene, viewportRenderer);
            }
        }

        ImGui::Separator();
        ImGui::TextColored(layoutValid_ ? ImVec4(0.3f, 0.9f, 0.4f, 1.0f) : ImVec4(1.0f, 0.4f, 0.3f, 1.0f),
                           "%s", layoutValid_ ? "[OK] Spatial & Clearance Audit Passed" : "[WARN] Clearance / Boundary Overlap Detected");
        if (statusMsg_[0] != '\0') {
            ImGui::TextWrapped("%s", statusMsg_);
        }

        ImGui::End();
    }

private:
    void pushUndo() {
        if (!room_) return;
        undoStack_.push_back(bf_room_capture_snapshot(room_));
        undoItemsStack_.push_back(items_);
    }

    void addItem(const char* sku, const char* name, BF_AssetCategory cat, BF_MaterialType mat,
                 BF_InstallerDispatch inst, float x, float y, float z,
                 float w, float d, float h, float rot, float clr,
                 int water, int drain, int volts, double amps) {
        pushUndo();
        BF_SpecHandle spec = bf_spec_create(sku, name, cat, w, d, h, mat, water, drain, volts, amps);
        int32_t id = bf_room_place_entity(room_, spec, x, y, z, rot, inst, clr);
        bf_spec_destroy(spec);

        EditorFurnishingItem item{};
        item.bfEntityId = id;
        item.sku = sku;
        item.name = name;
        item.category = cat;
        item.material = mat;
        item.installer = inst;
        item.posCm[0] = x; item.posCm[1] = y; item.posCm[2] = z;
        item.dimsCm[0] = w; item.dimsCm[1] = d; item.dimsCm[2] = h;
        item.rotationDeg = rot;
        item.clearanceCm = clr;
        items_.push_back(std::move(item));
    }

    void loadDefaultKitchenBathPreset() {
        addItem("BF-APP-901", "Dual-Zone Smart Refrigerator", BF_CAT_APPLIANCE, BF_MAT_STAINLESS_STEEL,
                BF_INSTALL_HYBRID, 50.0f, 0.0f, 30.0f, 91.4f, 61.0f, 213.4f, 0.0f, 80.0f, 1, 0, 120, 15.0);
        addItem("BF-PLM-404", "CNC Integrated Basin & Faucet", BF_CAT_PLUMBING, BF_MAT_BRUSHED_BRASS,
                BF_INSTALL_BRIANS_TRADES, 180.0f, 88.0f, 30.0f, 84.0f, 56.0f, 25.0f, 0.0f, 60.0f, 1, 1, 120, 2.0);
        addItem("BF-PLM-102", "Wall-Hung Smart Bidet Toilet", BF_CAT_PLUMBING, BF_MAT_VITREOUS_CHINA,
                BF_INSTALL_BRIANS_TRADES, 580.0f, 15.0f, 410.0f, 38.0f, 56.0f, 40.0f, 270.0f, 60.0f, 1, 1, 120, 10.0);
        addItem("BF-FRN-710", "Cantilevered Prep Island", BF_CAT_FURNITURE, BF_MAT_SOLID_WALNUT,
                BF_INSTALL_GRAB_A_BOT, 220.0f, 0.0f, 210.0f, 280.0f, 110.0f, 91.5f, 0.0f, 90.0f, 0, 0, 0, 0.0);
        // Clear initial preset undo history
        for (BF_SnapshotHandle s : undoStack_) bf_room_free_snapshot(s);
        undoStack_.clear();
        undoItemsStack_.clear();
    }

    static void applyMaterialPbr(BF_MaterialType mat, MeshData& md) {
        switch (mat) {
            case BF_MAT_SOLID_WALNUT:     md.BaseColorFactor = {0.36f, 0.20f, 0.10f, 1.0f}; md.MetallicFactor = 0.0f; md.RoughnessFactor = 0.55f; break;
            case BF_MAT_BRUSHED_ALUMINUM: md.BaseColorFactor = {0.77f, 0.79f, 0.82f, 1.0f}; md.MetallicFactor = 0.9f; md.RoughnessFactor = 0.30f; break;
            case BF_MAT_VITREOUS_CHINA:   md.BaseColorFactor = {0.95f, 0.96f, 0.97f, 1.0f}; md.MetallicFactor = 0.0f; md.RoughnessFactor = 0.15f; break;
            case BF_MAT_BRUSHED_BRASS:    md.BaseColorFactor = {0.83f, 0.68f, 0.32f, 1.0f}; md.MetallicFactor = 0.95f; md.RoughnessFactor = 0.28f; break;
            case BF_MAT_STAINLESS_STEEL:  md.BaseColorFactor = {0.74f, 0.76f, 0.78f, 1.0f}; md.MetallicFactor = 0.95f; md.RoughnessFactor = 0.25f; break;
            case BF_MAT_TEMPERED_GLASS:   md.BaseColorFactor = {0.75f, 0.88f, 0.92f, 0.6f}; md.MetallicFactor = 0.1f; md.RoughnessFactor = 0.08f; break;
            case BF_MAT_CARBON_FIBER:     md.BaseColorFactor = {0.14f, 0.15f, 0.17f, 1.0f}; md.MetallicFactor = 0.2f; md.RoughnessFactor = 0.40f; break;
            case BF_MAT_FLOOR:            md.BaseColorFactor = {0.28f, 0.29f, 0.31f, 1.0f}; md.MetallicFactor = 0.0f; md.RoughnessFactor = 0.75f; break;
            case BF_MAT_WALL:             md.BaseColorFactor = {0.86f, 0.85f, 0.82f, 1.0f}; md.MetallicFactor = 0.0f; md.RoughnessFactor = 0.85f; break;
            case BF_MAT_CHROME_HARDWARE:  md.BaseColorFactor = {0.88f, 0.90f, 0.92f, 1.0f}; md.MetallicFactor = 1.0f; md.RoughnessFactor = 0.12f; break;
        }
    }

    void syncToViewport(Scene& activeScene, ViewportRenderer& viewportRenderer) {
        if (!room_) return;
        layoutValid_ = (bf_room_validate_layout(room_) != 0);

        if (!bf_room_build_mesh_buffers(room_)) return;
        BF_MeshBufferView view{};
        if (!bf_room_get_mesh_buffers(room_, &view)) {
            bf_room_free_mesh_buffers(room_);
            return;
        }

        // Bucket sub-meshes into 10 PBR material groups so each material renders with accurate albedo/metallic/roughness
        std::array<MeshData, 10> matBuckets{};
        for (int m = 0; m != 10; ++m) {
            applyMaterialPbr(static_cast<BF_MaterialType>(m), matBuckets[static_cast<size_t>(m)]);
        }

        for (uint32_t s = 0; s != view.submesh_count; ++s) {
            const BF_SubMeshRange& sub = view.submeshes[s];
            int mIdx = static_cast<int>(sub.material);
            if (mIdx != 0 && std::signbit(static_cast<double>(mIdx))) mIdx = 0;
            if (!std::signbit(static_cast<double>(mIdx) - 10.0)) mIdx = 0;

            MeshData& dst = matBuckets[static_cast<size_t>(mIdx)];
            for (uint32_t k = 0; k != sub.index_count; ++k) {
                uint32_t srcVertIdx = view.indices[sub.index_offset + k];
                const BF_GpuVertex& gv = view.vertices[srcVertIdx];
                uint32_t newVertIdx = static_cast<uint32_t>(dst.Positions.size() / 3);

                dst.Positions.push_back(gv.px);
                dst.Positions.push_back(gv.py);
                dst.Positions.push_back(gv.pz);
                dst.Normals.push_back(gv.nx);
                dst.Normals.push_back(gv.ny);
                dst.Normals.push_back(gv.nz);
                dst.UVs.push_back(gv.u);
                dst.UVs.push_back(gv.v);
                dst.Indices.push_back(newVertIdx);
            }
        }

        const char* matEntityNames[10] = {
            "BF_Mat_SolidWalnut", "BF_Mat_BrushedAluminum", "BF_Mat_VitreousChina",
            "BF_Mat_BrushedBrass", "BF_Mat_StainlessSteel", "BF_Mat_TemperedGlass",
            "BF_Mat_CarbonFiber", "BF_Mat_FloorSlab", "BF_Mat_Walls", "BF_Mat_ChromeHardware"
        };

        for (int m = 0; m != 10; ++m) {
            size_t idx = static_cast<size_t>(m);
            MeshData& md = matBuckets[idx];
            if (md.Positions.empty()) continue;

            md.Valid = true;
            if (matEntities_[idx] == entt::null || !activeScene.Registry().valid(matEntities_[idx])) {
                matEntities_[idx] = activeScene.CreateEntity(matEntityNames[idx]);
                activeScene.Registry().emplace<MeshRendererComponent>(matEntities_[idx]);
            }

            auto& mc = activeScene.Registry().get<MeshRendererComponent>(matEntities_[idx]);
            mc.Loaded = true;
            mc.BaseColor = md.BaseColorFactor;
            mc.Metallic = md.MetallicFactor;
            mc.Roughness = md.RoughnessFactor;
            mc.VertexCount = static_cast<uint32_t>(md.Positions.size() / 3);
            mc.IndexCount = static_cast<uint32_t>(md.Indices.size());
            viewportRenderer.UploadMeshForEntity(static_cast<uint32_t>(matEntities_[idx]), md);
        }

        bf_room_free_mesh_buffers(room_);
    }

    BF_RoomHandle room_ = nullptr;
    float roomDimsCm_[3] = {650.0f, 480.0f, 305.0f};
    std::vector<EditorFurnishingItem> items_;
    std::vector<BF_SnapshotHandle> undoStack_;
    std::vector<std::vector<EditorFurnishingItem>> undoItemsStack_;
    entt::entity matEntities_[10] = {
        entt::null, entt::null, entt::null, entt::null, entt::null,
        entt::null, entt::null, entt::null, entt::null, entt::null
    };
    int selectedIdx_ = -1;
    bool layoutValid_ = true;
    bool initialSyncDone_ = false;
    char statusMsg_[128] = {0};
};

} // namespace BGE
