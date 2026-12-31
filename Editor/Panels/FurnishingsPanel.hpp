#pragma once
#include "BriansFurnishingsCAPI.h"
#include "ECS/Scene.hpp"
#include "ECS/Components.hpp"
#include "Serialization/GLBAssetLoader.hpp"
#include "Renderer/ViewportRenderer.hpp"
#include "imgui.h"
#include "ImGuizmo.h"
#include "glm/glm.hpp"
#include "glm/gtc/matrix_transform.hpp"
#include "glm/gtc/type_ptr.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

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
    bool requiresWater = false;
    bool requiresDrain = false;
    int voltage = 0;
    float amperage = 0.0f;
};

class FurnishingsPanel {
public:
    bool Visible = true;
    std::function<void()> OpenStudio; // set when the Furniture Studio is built in

    FurnishingsPanel() {
        room_ = bf_room_create("BGE Interior Wing", roomDimsCm_[0], roomDimsCm_[1], roomDimsCm_[2]);
        loadDefaultKitchenBathPreset();
    }

    ~FurnishingsPanel() {
        for (BF_SnapshotHandle s : undoStack_) bf_room_free_snapshot(s);
        if (room_) bf_room_destroy(room_);
    }

    void OnImGuiRender(Scene& activeScene, ViewportRenderer& viewportRenderer) {
        // Once a drag ends, store the room as a model file so it survives saving, Play/Stop and export.
        if (bakePending_ && !ImGui::IsAnyMouseDown()) bakeToFile(activeScene);

        if (!Visible) return;
        if (!ImGui::Begin("BriansFurnishings CAD", &Visible)) {
            ImGui::End();
            return;
        }

        ImGui::Text("Room Planner: Layout, Clearances & MEP Dispatch");
        if (OpenStudio && ImGui::Button("Design a piece in the Furniture Studio", ImVec2(-1, 0))) OpenStudio();
        ImGui::Separator();

        if (ImGui::Button(findRoom(activeScene) != entt::null ? "Refresh Room in Scene" : "Place Room in Scene")) syncToViewport(activeScene, viewportRenderer);
        ImGui::SameLine();
        if (ImGui::Button("Reset Preset")) {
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
            readItemsFromRoom();
            syncToViewport(activeScene, viewportRenderer);
        }
        ImGui::SameLine();
        if (ImGui::Button("Save .bdb")) {
            if (bf_room_export_bdb(room_, bdbPath_, 1)) {
                snprintf(statusMsg_, sizeof(statusMsg_), "Saved %s", bdbPath_);
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Load .bdb")) {
            BF_RoomHandle imported = bf_room_import_bdb(bdbPath_);
            if (imported) {
                pushUndo();
                if (room_) bf_room_destroy(room_);
                room_ = imported;
                double w = 0, l = 0, c = 0;
                bf_room_get_dimensions(room_, &w, &l, &c);
                roomDimsCm_[0] = static_cast<float>(w); roomDimsCm_[1] = static_cast<float>(l); roomDimsCm_[2] = static_cast<float>(c);
                readItemsFromRoom();
                syncToViewport(activeScene, viewportRenderer);
                snprintf(statusMsg_, sizeof(statusMsg_), "Loaded %s (%u entities)", bdbPath_, bf_room_get_entity_count(room_));
            } else {
                snprintf(statusMsg_, sizeof(statusMsg_), "Failed to open %s", bdbPath_);
            }
        }
        ImGui::InputText("BDB File", bdbPath_, sizeof(bdbPath_));

        ImGui::Separator();
        if (ImGui::Button("+ Walnut Island")) {
            addItem("BF-FRN-710", "Cantilevered Prep Island", BF_CAT_FURNITURE, BF_MAT_SOLID_WALNUT,
                    BF_INSTALL_GRAB_A_BOT, 220.0f, 0.0f, 210.0f, 240.0f, 100.0f, 91.5f, 0.0f, 90.0f,
                    0, 0, 0, 0.0f);
            syncToViewport(activeScene, viewportRenderer);
        }
        ImGui::SameLine();
        if (ImGui::Button("+ Brass Basin")) {
            addItem("BF-PLM-404", "CNC Integrated Basin & Faucet", BF_CAT_PLUMBING, BF_MAT_BRUSHED_BRASS,
                    BF_INSTALL_BRIANS_TRADES, 180.0f, 88.0f, 30.0f, 84.0f, 56.0f, 25.0f, 0.0f, 60.0f,
                    1, 1, 120, 2.0f);
            syncToViewport(activeScene, viewportRenderer);
        }
        ImGui::SameLine();
        if (ImGui::Button("+ Smart Fridge")) {
            addItem("BF-APP-901", "Dual-Zone Smart Refrigerator", BF_CAT_APPLIANCE, BF_MAT_STAINLESS_STEEL,
                    BF_INSTALL_HYBRID, 50.0f, 0.0f, 30.0f, 91.4f, 61.0f, 213.4f, 0.0f, 80.0f,
                    1, 0, 120, 15.0f);
            syncToViewport(activeScene, viewportRenderer);
        }

        ImGui::Separator();
        ImGui::Text("Placed Fixtures (%zu) - Click to Edit / Gizmo:", items_.size());
        for (size_t i = 0; i != items_.size(); ++i) {
            char label[128];
            snprintf(label, sizeof(label), "[%s] %s##bf_%zu", items_[i].sku.c_str(), items_[i].name.c_str(), i);
            if (ImGui::Selectable(label, selectedIdx_ == static_cast<int>(i))) {
                selectedIdx_ = static_cast<int>(i);
            }
        }

        if (selectedIdx_ != -1 && static_cast<size_t>(selectedIdx_) != items_.size()) {
            EditorFurnishingItem& sel = items_[static_cast<size_t>(selectedIdx_)];
            ImGui::Separator();
            ImGui::Text("Inspector: %s", sel.name.c_str());
            if (ImGui::RadioButton("Gizmo Move", gizmoOp_ == ImGuizmo::TRANSLATE)) gizmoOp_ = ImGuizmo::TRANSLATE;
            ImGui::SameLine();
            if (ImGui::RadioButton("Gizmo Rotate", gizmoOp_ == ImGuizmo::ROTATE)) gizmoOp_ = ImGuizmo::ROTATE;

            bool changed = false;
            // One undo step per drag, taken before the value moves.
            auto track = [&](bool edited) {
                if (ImGui::IsItemActivated()) pushUndo();
                changed |= edited;
            };
            float rotation = sel.rotationDeg;
            track(ImGui::DragFloat3("Position (cm)", sel.posCm, 2.0f, 0.0f, 2000.0f));
            track(ImGui::DragFloat("Rotation (deg)", &rotation, 1.0f, -360.0f, 360.0f));
            track(ImGui::DragFloat3("CAD Dims W/D/H (cm)", sel.dimsCm, 1.0f, 1.0f, 600.0f));

            if (changed) {
                if (rotation != sel.rotationDeg) turnTo(sel, rotation);
                pushItem(sel);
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
        int waterLines = 0, drainLines = 0, tradesJobs = 0, botJobs = 0, hybridJobs = 0;
        float totalWatts = 0.0f;
        for (const auto& it : items_) {
            if (it.requiresWater) ++waterLines;
            if (it.requiresDrain) ++drainLines;
            totalWatts += static_cast<float>(it.voltage) * it.amperage;
            if (it.installer == BF_INSTALL_BRIANS_TRADES) ++tradesJobs;
            else if (it.installer == BF_INSTALL_GRAB_A_BOT) ++botJobs;
            else ++hybridJobs;
        }
        ImGui::Text("MEP Rough-In Totals: Water=%d | Drain=%d | Load=%.0f W", waterLines, drainLines, totalWatts);
        ImGui::Text("Dispatch Queue: BriansTrades=%d | Grab-a-Bot=%d | Hybrid=%d", tradesJobs, botJobs, hybridJobs);

        ImGui::TextColored(layoutValid_ ? ImVec4(0.3f, 0.9f, 0.4f, 1.0f) : ImVec4(1.0f, 0.4f, 0.3f, 1.0f),
                           "%s", layoutValid_ ? "[OK] Everything fits, with room to walk" : "[WARN]");
        if (!layoutValid_) { ImGui::SameLine(); ImGui::TextWrapped("%s", issue_); }
        if (statusMsg_[0] != '\0') {
            ImGui::TextWrapped("%s", statusMsg_);
        }

        ImGui::End();
    }

    void RenderGizmoOverlay(const glm::mat4& viewMat, const glm::mat4& projMat,
                            Scene& activeScene, ViewportRenderer& viewportRenderer) {
        if (!room_ || !Visible || findRoom(activeScene) == entt::null || selectedIdx_ == -1 || static_cast<size_t>(selectedIdx_) == items_.size()) return;
        EditorFurnishingItem& sel = items_[static_cast<size_t>(selectedIdx_)];

        // The handle sits at the centre of the piece, which is also what it turns about.
        float spanX = 0, spanZ = 0;
        spans(sel, spanX, spanZ);
        glm::mat4 model(1.0f);
        model = glm::translate(model, glm::vec3((sel.posCm[0] + spanX / 2) / 100.0f, sel.posCm[1] / 100.0f, (sel.posCm[2] + spanZ / 2) / 100.0f));
        model = glm::rotate(model, glm::radians(sel.rotationDeg), glm::vec3(0.0f, 1.0f, 0.0f));

        ImGuizmo::PushID("BriansFurnishings");
        const auto op = gizmoOp_ == ImGuizmo::ROTATE ? ImGuizmo::ROTATE_Y : gizmoOp_;
        const bool moved = ImGuizmo::Manipulate(glm::value_ptr(viewMat), glm::value_ptr(projMat), op, ImGuizmo::WORLD, glm::value_ptr(model));
        const bool using_ = ImGuizmo::IsUsing();
        ImGuizmo::PopID();
        if (using_ && !gizmoActive_) pushUndo();
        gizmoActive_ = using_;
        if (moved) {
            sel.posCm[0] = model[3][0] * 100.0f - spanX / 2;
            sel.posCm[1] = model[3][1] * 100.0f;
            sel.posCm[2] = model[3][2] * 100.0f - spanZ / 2;
            if (op == ImGuizmo::ROTATE_Y) turnTo(sel, glm::degrees(std::atan2(-model[0][2], model[0][0])));
            pushItem(sel);
            syncToViewport(activeScene, viewportRenderer);
        }
    }

    // Puts a Furniture Studio design in the room, in the first free spot along the walls.
    std::string PlaceDesign(const std::string& json, Scene& activeScene, ViewportRenderer& viewportRenderer) {
        BF_DesignHandle design = bf_design_from_json(json.c_str());
        if (!design || !room_) { bf_design_destroy(design); return ""; }
        pushUndo();
        double w = 0, d = 0, h = 0, roomW = 0, roomL = 0;
        bf_design_get_size(design, &w, &d, &h);
        bf_room_get_dimensions(room_, &roomW, &roomL, nullptr);
        const int32_t id = bf_room_place_design(room_, design, 0, 0, 0, 0, BF_INSTALL_HYBRID, 0);
        bf_design_destroy(design);
        if (id < 0) return "";
        const int before = [&] {
            bf_room_update_entity_transform(room_, id, -1e5, 0, -1e5, 0);
            return bf_room_audit_layout(room_, nullptr, 0) - 1; // it is only outside the room there
        }();
        double x = std::max(0.0, (roomW - w) / 2), z = std::max(0.0, (roomL - d) / 2);
        bool found = false;
        for (double tz = 0; !found && tz + d <= roomL; tz += 20)
            for (double tx = 0; !found && tx + w <= roomW; tx += 20) {
                bf_room_update_entity_transform(room_, id, tx, 0, tz, 0);
                if (bf_room_audit_layout(room_, nullptr, 0) <= before) { x = tx; z = tz; found = true; }
            }
        bf_room_update_entity_transform(room_, id, x, 0, z, 0);
        readItemsFromRoom();
        selectedIdx_ = static_cast<int>(items_.size()) - 1;
        Visible = true;
        syncToViewport(activeScene, viewportRenderer);
        return found ? "Placed in the room plan" : "Placed in the room plan, but it needs more space there";
    }

private:
    void pushUndo() {
        if (!room_) return;
        undoStack_.push_back(bf_room_capture_snapshot(room_));
        if (undoStack_.size() > 100) {
            bf_room_free_snapshot(undoStack_.front());
            undoStack_.erase(undoStack_.begin());
        }
    }

    static void spans(const EditorFurnishingItem& it, float& x, float& z) {
        const bool sideways = std::lround(it.rotationDeg / 90.0f) % 2 != 0;
        x = it.dimsCm[sideways ? 1 : 0];
        z = it.dimsCm[sideways ? 0 : 1];
    }

    // Turns a piece about its centre; its stored corner moves to match.
    static void turnTo(EditorFurnishingItem& it, float degrees) {
        float x0, z0, x1, z1;
        spans(it, x0, z0);
        it.rotationDeg = degrees;
        spans(it, x1, z1);
        it.posCm[0] += (x0 - x1) / 2;
        it.posCm[2] += (z0 - z1) / 2;
    }

    void pushItem(const EditorFurnishingItem& it) {
        bf_room_update_entity_transform(room_, it.bfEntityId, it.posCm[0], it.posCm[1], it.posCm[2], it.rotationDeg);
        bf_room_resize_entity(room_, it.bfEntityId, it.dimsCm[0], it.dimsCm[1], it.dimsCm[2]);
    }

    void readItemsFromRoom() {
        items_.clear();
        selectedIdx_ = -1;
        BF_EntityInfo info;
        for (uint32_t i = 0; bf_room_get_entity(room_, i, &info); ++i) {
            EditorFurnishingItem item{};
            item.bfEntityId = info.id;
            item.sku = info.sku;
            item.name = info.name;
            item.category = info.category;
            item.material = info.material;
            item.installer = info.installer;
            item.posCm[0] = static_cast<float>(info.x_cm); item.posCm[1] = static_cast<float>(info.y_cm); item.posCm[2] = static_cast<float>(info.z_cm);
            item.dimsCm[0] = static_cast<float>(info.width_cm); item.dimsCm[1] = static_cast<float>(info.depth_cm); item.dimsCm[2] = static_cast<float>(info.height_cm);
            item.rotationDeg = static_cast<float>(info.rotation_deg);
            item.clearanceCm = static_cast<float>(info.clearance_cm);
            item.requiresWater = info.requires_water != 0;
            item.requiresDrain = info.requires_drain != 0;
            item.voltage = info.voltage;
            item.amperage = static_cast<float>(info.amperage);
            items_.push_back(std::move(item));
        }
    }

    void addItem(const char* sku, const char* name, BF_AssetCategory cat, BF_MaterialType mat,
                 BF_InstallerDispatch inst, float x, float y, float z,
                 float w, float d, float h, float rot, float clr,
                 int water, int drain, int volts, float amps) {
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
        item.requiresWater = (water != 0);
        item.requiresDrain = (drain != 0);
        item.voltage = volts;
        item.amperage = amps;
        items_.push_back(std::move(item));
    }

    void loadDefaultKitchenBathPreset() {
        addItem("BF-APP-901", "Dual-Zone Smart Refrigerator", BF_CAT_APPLIANCE, BF_MAT_STAINLESS_STEEL,
                BF_INSTALL_HYBRID, 50.0f, 0.0f, 30.0f, 91.4f, 61.0f, 213.4f, 0.0f, 80.0f, 1, 0, 120, 15.0f);
        addItem("BF-PLM-404", "CNC Integrated Basin & Faucet", BF_CAT_PLUMBING, BF_MAT_BRUSHED_BRASS,
                BF_INSTALL_BRIANS_TRADES, 180.0f, 88.0f, 30.0f, 84.0f, 56.0f, 25.0f, 0.0f, 60.0f, 1, 1, 120, 2.0f);
        addItem("BF-PLM-102", "Wall-Hung Smart Bidet Toilet", BF_CAT_PLUMBING, BF_MAT_VITREOUS_CHINA,
                BF_INSTALL_BRIANS_TRADES, 580.0f, 15.0f, 410.0f, 38.0f, 56.0f, 40.0f, 270.0f, 60.0f, 1, 1, 120, 10.0f);
        addItem("BF-FRN-710", "Cantilevered Prep Island", BF_CAT_FURNITURE, BF_MAT_SOLID_WALNUT,
                BF_INSTALL_GRAB_A_BOT, 220.0f, 0.0f, 210.0f, 280.0f, 110.0f, 91.5f, 0.0f, 90.0f, 0, 0, 0, 0.0f);
        for (BF_SnapshotHandle s : undoStack_) bf_room_free_snapshot(s);
        undoStack_.clear();
    }

    static constexpr const char* kRoomFile = "Sandbox/GeneratedAssets/Furnishings/Room.glb";

    // The room is one object in the scene. Look it up by its file as well, because Play/Stop and
    // loading a scene give it a new id.
    entt::entity findRoom(Scene& scene) {
        auto& reg = scene.Registry();
        if (roomEntity_ != entt::null && reg.valid(roomEntity_) && reg.all_of<MeshRendererComponent>(roomEntity_)) return roomEntity_;
        roomEntity_ = entt::null;
        for (auto e : reg.view<MeshRendererComponent>())
            if (reg.get<MeshRendererComponent>(e).AssetPath == kRoomFile) roomEntity_ = e;
        return roomEntity_;
    }

    void bakeToFile(Scene& scene) {
        bakePending_ = false;
        const entt::entity e = findRoom(scene);
        if (e == entt::null) return;
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(kRoomFile).parent_path(), ec);
        if (bf_room_export_glb(room_, kRoomFile)) scene.Registry().get<MeshRendererComponent>(e).AssetPath = kRoomFile;
        else snprintf(statusMsg_, sizeof(statusMsg_), "Could not write %s", kRoomFile);
    }

    static const EmbeddedTexture& materialTexture(BF_MaterialType mat) {
        static std::vector<EmbeddedTexture> cache(BF_MAT_COUNT);
        EmbeddedTexture& tex = cache[static_cast<size_t>(mat)];
        if (!tex.Valid) {
            constexpr int size = 256;
            tex.Width = tex.Height = size;
            tex.Channels = 4;
            tex.Pixels.resize(size * size * 4);
            tex.Valid = bf_material_render_texture(mat, size, tex.Pixels.data()) != 0;
        }
        return tex;
    }

    void syncToViewport(Scene& activeScene, ViewportRenderer& viewportRenderer) {
        if (!room_) return;
        layoutValid_ = (bf_room_audit_layout(room_, issue_, sizeof(issue_)) == 0);

        BF_MeshBufferView view{};
        if (!bf_room_build_mesh_buffers(room_) || !bf_room_get_mesh_buffers(room_, &view)) return;

        // One mesh, with a run of triangles per material
        MeshData md;
        for (int m = 0; m != BF_MAT_COUNT; ++m) {
            const auto mat = static_cast<BF_MaterialType>(m);
            BF_MaterialInfo info{};
            bf_material_get_info(mat, &info);
            const float repeat = 100.0f / info.tile_cm;
            SubMeshData sub;
            sub.IndexOffset = static_cast<uint32_t>(md.Indices.size());
            for (uint32_t s = 0; s != view.submesh_count; ++s) {
                const BF_SubMeshRange& range = view.submeshes[s];
                if (range.material != mat) continue;
                for (uint32_t k = 0; k != range.index_count; ++k) {
                    const BF_GpuVertex& gv = view.vertices[view.indices[range.index_offset + k]];
                    md.Indices.push_back(static_cast<uint32_t>(md.Positions.size() / 3));
                    md.Positions.insert(md.Positions.end(), {gv.px, gv.py, gv.pz});
                    md.Normals.insert(md.Normals.end(), {gv.nx, gv.ny, gv.nz});
                    md.UVs.insert(md.UVs.end(), {gv.u * repeat, gv.v * repeat});
                }
            }
            sub.IndexCount = static_cast<uint32_t>(md.Indices.size()) - sub.IndexOffset;
            if (sub.IndexCount == 0) continue;
            sub.BaseColorFactor = {1.0f, 1.0f, 1.0f, info.opacity};
            sub.MetallicFactor = info.metallic;
            sub.RoughnessFactor = info.roughness;
            sub.AlbedoTexture = materialTexture(mat);
            md.SubMeshes.push_back(std::move(sub));
        }
        bf_room_free_mesh_buffers(room_);
        md.Valid = !md.Positions.empty();

        entt::entity e = findRoom(activeScene);
        if (e == entt::null) {
            e = roomEntity_ = activeScene.CreateEntity("Room");
            activeScene.Registry().emplace<MeshRendererComponent>(e);
            // Just above a scene's own floor, so the two never flicker through each other
            activeScene.Registry().get<TransformComponent>(e).Position.y = 0.004f;
        }
        auto& mc = activeScene.Registry().get<MeshRendererComponent>(e);
        mc.Loaded = true;
        mc.BaseColor = {1.0f, 1.0f, 1.0f, 1.0f};
        mc.VertexCount = static_cast<uint32_t>(md.Positions.size() / 3);
        mc.IndexCount = static_cast<uint32_t>(md.Indices.size());
        viewportRenderer.UploadMeshForEntity(static_cast<uint32_t>(e), md);
        bakePending_ = true;
    }

    BF_RoomHandle room_ = nullptr;
    float roomDimsCm_[3] = {650.0f, 480.0f, 305.0f};
    std::vector<EditorFurnishingItem> items_;
    std::vector<BF_SnapshotHandle> undoStack_;
    entt::entity roomEntity_ = entt::null;
    int selectedIdx_ = -1;
    ImGuizmo::OPERATION gizmoOp_ = ImGuizmo::TRANSLATE;
    bool layoutValid_ = true;
    bool gizmoActive_ = false;
    char issue_[192] = {0};
    bool bakePending_ = false;
    char bdbPath_[128] = "bge_interior_layout.bdb";
    char statusMsg_[192] = {0};
};

} // namespace BGE
