#pragma once

#include "../../Engine/Cinema/CinemaLiveSync.hpp"
#include <imgui.h>
#include <string>

namespace bge::editor {

class GenerativeCinemaPanel {
public:
    explicit GenerativeCinemaPanel(bge::cinema::CinemaLiveSync* live_sync)
        : live_sync_(live_sync) {}

    void Render() {
        if (!ImGui::Begin("Generative Cinema")) {
            ImGui::End();
            return;
        }

        if (!live_sync_) {
            ImGui::TextDisabled("CinemaLiveSync not attached.");
            ImGui::End();
            return;
        }

        if (!initialized_from_server_ && live_sync_->HasAsset()) {
            auto asset = live_sync_->GetLatestAsset();
            protag_ = asset.narrative_matrix.protagonist_ocean;
            antag_ = asset.narrative_matrix.antagonist_ocean;
            lambda_ = asset.narrative_matrix.illogicality_index;
            initialized_from_server_ = true;
        }

        if (ImGui::BeginTabBar("GenerativeCinemaTabs")) {
            if (ImGui::BeginTabItem("Two-Axis Matrix")) {
                RenderMatrixTab();
                ImGui::EndTabItem();
            }
            if (ImGui::BeginTabItem("HLS & Script Preview")) {
                RenderHlsPreviewTab();
                ImGui::EndTabItem();
            }
            ImGui::EndTabBar();
        }

        ImGui::End();
    }

private:
    void RenderMatrixTab() {
        ImGui::TextColored(ImVec4(0.35f, 0.85f, 0.55f, 1.0f), "Two-Axis Narrative Matrix (Port 8080)");
        ImGui::Separator();

        const char* presets[] = {
            "chaos_vs_malice",
            "dominion_of_evil",
            "detached_erasure",
            "scorched_earth"
        };
        ImGui::Combo("Conflict Archetype", &preset_idx_, presets, IM_ARRAYSIZE(presets));

        const char* outcomes[] = {
            "AUTO (From OCEAN)",
            "LETHAL_ELIMINATION",
            "TOTAL_SUBJUGATION_EVIL_WINS",
            "COLD_CONTAINMENT",
            "SCORCHED_EARTH_COLLAPSE",
            "PYRRHIC_VICTORY",
            "ASSIMILATION"
        };
        ImGui::Combo("Terminal Outcome", &outcome_idx_, outcomes, IM_ARRAYSIZE(outcomes));

        ImGui::SliderFloat("Illogicality Index (Lambda)", &lambda_, 0.0f, 1.0f, "%.2f");

        if (ImGui::CollapsingHeader("Axis 1: Protagonist OCEAN Vector", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::SliderFloat("Openness##P", &protag_.openness, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("Conscientiousness##P", &protag_.conscientiousness, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("Extraversion##P", &protag_.extraversion, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("Agreeableness##P", &protag_.agreeableness, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("Neuroticism##P", &protag_.neuroticism, 0.0f, 1.0f, "%.2f");
        }

        if (ImGui::CollapsingHeader("Axis 1: Antagonist OCEAN Vector", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::SliderFloat("Openness##A", &antag_.openness, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("Conscientiousness##A", &antag_.conscientiousness, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("Extraversion##A", &antag_.extraversion, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("Agreeableness##A", &antag_.agreeableness, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("Neuroticism##A", &antag_.neuroticism, 0.0f, 1.0f, "%.2f");
        }

        ImGui::Spacing();
        if (ImGui::Button("Regenerate Narrative", ImVec2(-1.0f, 32.0f))) {
            std::string chosen_outcome = (outcome_idx_ == 0) ? "" : outcomes[outcome_idx_];
            bool ok = live_sync_->TriggerRegenerate(
                presets[preset_idx_], protag_, antag_, lambda_, chosen_outcome
            );
            status_msg_ = ok
                ? "Regenerated & synced live Two-Axis scene!"
                : "Failed to reach GenerativeCinema server on 127.0.0.1:8080";
        }

        if (!status_msg_.empty()) {
            ImGui::TextWrapped("%s", status_msg_.c_str());
        }

        ImGui::Separator();
        if (live_sync_->HasAsset()) {
            auto asset = live_sync_->GetLatestAsset();
            ImGui::Text("Active Scene: %s", asset.scene_id.c_str());
            ImGui::Text("Archetype: %s", asset.narrative_matrix.archetype.c_str());
            ImGui::Text("Outcome: %s", asset.narrative_matrix.terminal_outcome.c_str());
            ImGui::Text("World Hash: %s", asset.engine_directives.enforce_world_logic_hash.c_str());
            ImGui::Text("Lethal NPC Resolution: %s",
                        asset.engine_directives.allow_lethal_npc_resolution ? "ENABLED" : "DISABLED");

            if (ImGui::CollapsingHeader("Axis 2: Propagated World Constraints")) {
                for (const auto& rule : asset.narrative_matrix.propagated_constraints) {
                    ImGui::BulletText("%s", rule.c_str());
                }
            }
        } else {
            ImGui::TextDisabled("Waiting for GenerativeCinema server on port 8080...");
        }
    }

    void RenderHlsPreviewTab() {
        auto hls = live_sync_->GetHlsPreview();
        ImGui::TextColored(ImVec4(0.35f, 0.85f, 0.55f, 1.0f), "Live Rolling HLS Broadcast Telemetry");
        ImGui::Separator();

        if (live_sync_->HasAsset()) {
            auto asset = live_sync_->GetLatestAsset();
            ImGui::Text("Manifest URL: %s", asset.hls_manifest.c_str());
            ImGui::Text("Spatial Audio: %s Surround (10-ch EAC3)", asset.audio_channels.c_str());
        }

        ImGui::Text("Rolling .ts Window Count: %d segments", hls.active_segment_count);
        ImGui::Text("Media Sequence (#EXT-X-MEDIA-SEQUENCE): %d", hls.media_sequence);
        ImGui::Separator();

        ImGui::TextColored(ImVec4(0.95f, 0.80f, 0.35f, 1.0f), "Generated Three-Act Spoken Dialogue Cues");
        if (hls.script_cues.empty()) {
            ImGui::TextDisabled("No dialogue cues fetched yet. Click Regenerate Narrative or start port 8080.");
        } else {
            for (const auto& cue : hls.script_cues) {
                ImGui::PushID(cue.act);
                if (ImGui::CollapsingHeader(
                        ("Act " + std::to_string(cue.act) + ": " + cue.beat).c_str(),
                        ImGuiTreeNodeFlags_DefaultOpen)) {
                    ImGui::TextColored(
                        cue.llm_generated ? ImVec4(0.4f, 0.9f, 0.5f, 1.0f) : ImVec4(0.6f, 0.75f, 0.9f, 1.0f),
                        "Source: %s",
                        cue.llm_generated ? "Local LLM + TTS Voice" : "Deterministic Two-Axis + TTS Voice"
                    );
                    ImGui::TextWrapped("%s", cue.dialogue_cue.c_str());
                }
                ImGui::PopID();
            }
        }

        if (!hls.manifest_raw.empty() && ImGui::CollapsingHeader("Raw stream.m3u8 Playlist")) {
            ImGui::TextUnformatted(hls.manifest_raw.c_str());
        }
    }

    bge::cinema::CinemaLiveSync* live_sync_ = nullptr;
    bool initialized_from_server_ = false;
    int preset_idx_ = 0;
    int outcome_idx_ = 0;
    float lambda_ = 0.35f;
    bge::cinema::OceanProfile protag_{0.65f, 0.12f, 0.70f, 0.35f, 0.30f};
    bge::cinema::OceanProfile antag_{0.80f, 0.92f, 0.55f, 0.05f, 0.20f};
    std::string status_msg_;
};

} // namespace bge::editor
