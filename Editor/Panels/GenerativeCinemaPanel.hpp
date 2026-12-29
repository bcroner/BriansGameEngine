#include <functional>
#include "../../Engine/Cinema/CinemaDirectorCamera.hpp"
#include <cstdlib>
#include <ctime>
#include <cstdio>
#include <cstring>
#include <vector>
#pragma once

#include "../../Engine/Cinema/CinemaLiveSync.hpp"
#include <imgui.h>
#include <string>

namespace bge::editor {

class GenerativeCinemaPanel {
public:
    explicit GenerativeCinemaPanel(bge::cinema::CinemaLiveSync* live_sync, bge::cinema::CinemaDirectorCamera* dir_cam = nullptr)
        : live_sync_(live_sync), director_cam_(dir_cam) {}

    std::function<void(const bge::cinema::CinemaSceneAsset&)> OnSpawnEnsembleCast;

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

        if (ImGui::CollapsingHeader("Axis 2: Custom World Axioms", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::Button("+ Add World Axiom")) {
                char id_buf[16];
                std::snprintf(id_buf, sizeof(id_buf), "AX_%02zu", custom_axioms_.size() + 1);
                custom_axioms_.push_back({
                    id_buf,
                    "Telepathic lie detection works within 10 meters",
                    "Negotiations occur via written terminals;Subordinates wear cognitive-static headsets",
                    true
                });
            }

            int remove_idx = -1;
            for (size_t i = 0; i < custom_axioms_.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                auto& ax = custom_axioms_[i];
                ImGui::Separator();
                ImGui::Text("Axiom %s", ax.axiom_id.c_str());
                ImGui::SameLine();
                ImGui::Checkbox("Breaks Physics", &ax.contradicts_baseline_physics);
                ImGui::SameLine();
                if (ImGui::SmallButton("Remove")) {
                    remove_idx = static_cast<int>(i);
                }

                char premise_buf[256];
                std::strncpy(premise_buf, ax.premise.c_str(), sizeof(premise_buf) - 1);
                premise_buf[sizeof(premise_buf) - 1] = '\0';
                if (ImGui::InputText("Premise", premise_buf, sizeof(premise_buf))) {
                    ax.premise = premise_buf;
                }

                char rules_buf[512];
                std::strncpy(rules_buf, ax.propagated_rules_csv.c_str(), sizeof(rules_buf) - 1);
                rules_buf[sizeof(rules_buf) - 1] = '\0';
                if (ImGui::InputText("Rules (; sep)", rules_buf, sizeof(rules_buf))) {
                    ax.propagated_rules_csv = rules_buf;
                }
                ImGui::PopID();
            }
            if (remove_idx >= 0) {
                custom_axioms_.erase(custom_axioms_.begin() + remove_idx);
            }
        }

        if (director_cam_) {
            bool cam_on = director_cam_->IsEnabled();
            if (ImGui::Checkbox("AI Director Camera (Act Framing & Victor Snap)", &cam_on)) {
                director_cam_->SetEnabled(cam_on);
            }
            const char* shot_name = "Disabled";
            switch (director_cam_->GetCurrentShot()) {
                case bge::cinema::DirectorShotMode::Act1_WideEstablishing: shot_name = "Act I: Wide Establishing"; break;
                case bge::cinema::DirectorShotMode::Act2_TenseConfrontation: shot_name = "Act II: Tight Confrontation + Dutch Tilt"; break;
                case bge::cinema::DirectorShotMode::Act3_VictorHeroFraming: shot_name = "Act III: Victor Hero Power Shot"; break;
                default: break;
            }
            ImGui::Text("Director Shot: %s | Focus: %s", shot_name, director_cam_->GetFocalTargetRole().c_str());
        }

        ImGui::Checkbox("Forbid Traditional Hero Victory", &forbid_hero_win_);
        ImGui::SameLine();
        if (ImGui::Button("Permute Random Big Arch")) {
            static bool seeded = false;
            if (!seeded) { std::srand(static_cast<unsigned int>(std::time(nullptr))); seeded = true; }
            int rand_seed = std::rand();
            const char* all_presets[] = {"chaos_vs_malice", "dominion_of_evil", "detached_erasure", "scorched_earth"};
            preset_idx_ = rand_seed % 4;
            protag_.openness = (std::rand() % 100) / 100.0f;
            protag_.conscientiousness = (std::rand() % 100) / 100.0f;
            protag_.extraversion = (std::rand() % 100) / 100.0f;
            protag_.agreeableness = (std::rand() % 100) / 100.0f;
            protag_.neuroticism = (std::rand() % 100) / 100.0f;
            antag_.openness = (std::rand() % 100) / 100.0f;
            antag_.conscientiousness = (std::rand() % 100) / 100.0f;
            antag_.extraversion = (std::rand() % 100) / 100.0f;
            antag_.agreeableness = (std::rand() % 100) / 100.0f;
            antag_.neuroticism = (std::rand() % 100) / 100.0f;
            lambda_ = (std::rand() % 100) / 100.0f;

            std::string chosen_outcome = (outcome_idx_ == 0) ? "" : outcomes[outcome_idx_];
            bool ok = live_sync_->TriggerRegenerate(
                all_presets[preset_idx_], protag_, antag_, lambda_, chosen_outcome, custom_axioms_
            );
            status_msg_ = ok
                ? "Permuted new non-Hollywood Big Arch & OCEAN collision!"
                : "Server offline on 127.0.0.1:8080";
        }

        ImGui::Spacing();
        if (ImGui::Button("Regenerate Narrative", ImVec2(-1.0f, 32.0f))) {
            std::string chosen_outcome = (outcome_idx_ == 0) ? "" : outcomes[outcome_idx_];
            bool ok = live_sync_->TriggerRegenerate(
                presets[preset_idx_], protag_, antag_, lambda_, chosen_outcome, custom_axioms_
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

            if (ImGui::CollapsingHeader("Ensemble Cast & Succession Registry", ImGuiTreeNodeFlags_DefaultOpen)) {
                const auto& roster = asset.narrative_matrix.cast_roster;
                ImGui::Text("Cast Size: %d | Handoff Trigger: %s",
                            roster.cast_count, roster.handoff_trigger.c_str());
                if (!roster.designated_successor_name.empty()) {
                    ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.30f, 1.0f),
                                       "Designated Successor: %s", roster.designated_successor_name.c_str());
                }
                if (OnSpawnEnsembleCast && ImGui::Button("Spawn Ensemble Cast into 3D Scene", ImVec2(-1.0f, 26.0f))) {
                    OnSpawnEnsembleCast(asset);
                }
                for (const auto& m : roster.members) {
                    ImGui::BulletText("[%s | %s] %s (O:%.2f C:%.2f E:%.2f A:%.2f N:%.2f)",
                                      m.faction.c_str(), m.narrative_slot.c_str(), m.display_name.c_str(),
                                      m.ocean.openness, m.ocean.conscientiousness, m.ocean.extraversion,
                                      m.ocean.agreeableness, m.ocean.neuroticism);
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
    bge::cinema::CinemaDirectorCamera* director_cam_ = nullptr;
    bool initialized_from_server_ = false;
    bool forbid_hero_win_ = true;
    int preset_idx_ = 0;
    int outcome_idx_ = 0;
    float lambda_ = 0.35f;
    bge::cinema::OceanProfile protag_{0.65f, 0.12f, 0.70f, 0.35f, 0.30f};
    bge::cinema::OceanProfile antag_{0.80f, 0.92f, 0.55f, 0.05f, 0.20f};
    std::vector<bge::cinema::CustomWorldAxiom> custom_axioms_;
    std::string status_msg_;
};

} // namespace bge::editor
