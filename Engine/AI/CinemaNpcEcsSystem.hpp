#pragma once

#include "../Cinema/CinemaLiveSync.hpp"
#include "GenerativeGamingBridge.hpp"

#include "CinemaNpcController.hpp"
#include "../ECS/Scene.hpp"
#include "../ECS/Components.hpp"
#include <algorithm>
#include <cmath>
#include <string>

namespace bge::ai {

class CinemaNpcEcsSystem {
public:

    // --- GenerativeGaming Narrative Bridge Hooks ---
    static inline void NotifyCombatHit(const std::string& attackerRole, const std::string& targetRole, float normalizedDamage, const std::string& axiomId = "") {
        BriansEngine::AI::GenerativeGamingBridge::Get().EmitEvent({
            .eventType = "COMBAT_HIT",
            .actorRole = attackerRole,
            .targetRole = targetRole,
            .magnitude = normalizedDamage,
            .worldAxiomId = axiomId
        });
    }

    static inline void NotifyAxiomViolation(const std::string& actorRole, const std::string& axiomId, float severity = 0.75f) {
        BriansEngine::AI::GenerativeGamingBridge::Get().EmitEvent({
            .eventType = "AXIOM_VIOLATION",
            .actorRole = actorRole,
            .targetRole = "world",
            .magnitude = severity,
            .worldAxiomId = axiomId
        });
    }

    static void ApplyWorldConstraints(
        BGE::Scene& scene,
        const std::vector<std::string>& constraints,
        float dt
    ) {
        bool low_gravity = false;
        for (const auto& c : constraints) {
            if (c.find("gravity") != std::string::npos || c.find("Gravity") != std::string::npos) {
                low_gravity = true;
            }
        }
        if (low_gravity) {
            auto view = scene.Registry().view<BGE::CinemaCharacterComponent, BGE::TransformComponent>();
            for (auto [entity, cc, tx] : view.each()) {
                if (tx.Scale.x > 0.01f && tx.Position.y < 3.5f) {
                    tx.Position.y += 0.6f * dt;
                }
            }
        }
    }

    static void ApplyRemoteGccInput(
        BGE::Scene& scene,
        const bge::cinema::GccRemoteInput& input,
        const std::string& focal_role
    ) {
        static int last_applied_seq = 0;
        if (!(input.seq > last_applied_seq)) return;
        last_applied_seq = input.seq;

        std::string active_role = (input.target_role == "auto" || input.target_role.empty())
            ? ((focal_role == "antagonist") ? "antagonist" : "protagonist")
            : input.target_role;

        auto& reg = scene.Registry();
        entt::entity controlled = entt::null;
        entt::entity opponent = entt::null;

        auto view = reg.view<BGE::TagComponent, BGE::TransformComponent>();
        for (auto [entity, tag_comp, tx] : view.each()) {
            if (!(tx.Scale.x > 0.01f)) continue;
            std::string role = "";
            if (tag_comp.Tag == "Protagonist" || tag_comp.Tag == "PlayerHero") role = "protagonist";
            else if (tag_comp.Tag == "Antagonist" || tag_comp.Tag == "SeekerDrone") role = "antagonist";
            if (reg.all_of<BGE::CinemaCharacterComponent>(entity)) {
                role = reg.get<BGE::CinemaCharacterComponent>(entity).Role;
            }
            if (role == active_role) controlled = entity;
            else if (!role.empty()) opponent = entity;
        }

        if (controlled == entt::null) return;
        auto& ctrl_tx = reg.get<BGE::TransformComponent>(controlled);
        ctrl_tx.Position.x += input.move_x * 1.5f;
        ctrl_tx.Position.z += input.move_z * 1.5f;

        if (input.action == "STRIKE" && opponent != entt::null) {
            auto& opp_tx = reg.get<BGE::TransformComponent>(opponent);
            if (!(glm::length(opp_tx.Position - ctrl_tx.Position) >= 4.5f) && opp_tx.Scale.x > 0.01f) {
                opp_tx.Scale = glm::vec3(0.0f);
                std::string opp_role = (active_role == "protagonist") ? "antagonist" : "protagonist";
                NotifyCombatHit(active_role, opp_role, 0.85f, "GCC_REMOTE_STRIKE");
            }
        }
    }

    static void SpawnEnsembleCast(BGE::Scene& scene, const bge::cinema::CinemaSceneAsset& asset) {
        auto& reg = scene.Registry();
        const auto& members = asset.narrative_matrix.cast_roster.members;
        for (size_t i = 0; i < members.size(); ++i) {
            const auto& m = members[i];
            bool exists = false;
            auto view = reg.view<BGE::TagComponent>();
            for (auto [e, t] : view.each()) {
                if (t.Tag == m.display_name || t.Tag == m.character_id) {
                    exists = true;
                    break;
                }
            }
            if (exists) continue;

            entt::entity ent = scene.CreateEntity(m.display_name);
            auto& tx = reg.get<BGE::TransformComponent>(ent);
            float angle = static_cast<float>(i) * 1.25f;
            float radius = (m.narrative_slot == "protagonist" || m.narrative_slot == "antagonist") ? 5.0f : 8.5f;
            tx.Position = glm::vec3(std::cos(angle) * radius, 0.5f, std::sin(angle) * radius);
            tx.Scale = glm::vec3(1.0f);

            std::string role = (m.narrative_slot == "antagonist") ? "antagonist"
                             : (m.narrative_slot == "protagonist") ? "protagonist"
                             : "custom";
            bool sync_live = (m.narrative_slot == "protagonist" || m.narrative_slot == "antagonist");
            reg.emplace<BGE::CinemaCharacterComponent>(
                ent,
                role,
                sync_live,
                asset.engine_directives.allow_lethal_npc_resolution,
                m.ocean.openness,
                m.ocean.conscientiousness,
                m.ocean.extraversion,
                m.ocean.agreeableness,
                m.ocean.neuroticism
            );
        }
    }

    static void EnforceBigArchTrajectories(
        BGE::Scene& scene,
        const bge::cinema::CinemaSceneAsset& asset,
        float dt
    ) {
        static std::string last_arch_sig;
        static float arch_elapsed_sec = 0.0f;

        const auto& arch = asset.narrative_matrix.big_arch;
        if (arch.arch_signature != last_arch_sig) {
            last_arch_sig = arch.arch_signature;
            arch_elapsed_sec = 0.0f;
        }
        arch_elapsed_sec += dt;

        bool early_decap = (arch.protagonist_trajectory == "EARLY_DECAPITATION");
        bool doomed_protag = (!arch.protagonist_survives || !asset.engine_directives.protagonist_survives);

        // Eliminate Protagonist at 3.5s (Act II midpoint) on EARLY_DECAPITATION, or at 7.5s on terminal non-survival
        bool trigger_elimination =
            (early_decap && arch_elapsed_sec >= 3.5f) ||
            (doomed_protag && arch_elapsed_sec >= 7.5f);

        if (!trigger_elimination) return;

        auto& reg = scene.Registry();
        auto view = reg.view<BGE::TagComponent, BGE::TransformComponent>();
        for (auto [entity, tag_comp, tx] : view.each()) {
            bool is_protag = (tag_comp.Tag == "Protagonist" || tag_comp.Tag == "PlayerHero");
            bool is_antag = (tag_comp.Tag == "Antagonist" || tag_comp.Tag == "SeekerDrone");

            if (reg.all_of<BGE::CinemaCharacterComponent>(entity)) {
                const auto& cc = reg.get<BGE::CinemaCharacterComponent>(entity);
                if (cc.Role == "protagonist") is_protag = true;
                if (cc.Role == "antagonist") is_antag = true;
            }

            if (is_protag && tx.Scale.x > 0.01f) {
                tx.Scale = glm::vec3(0.0f);
                if (early_decap) {
                    NotifyAxiomViolation("antagonist", "EARLY_DECAPITATION", 0.90f);
                } else {
                    NotifyCombatHit("antagonist", "protagonist", 1.0f, "TERMINAL_NON_SURVIVAL");
                }
            } else if (is_antag && tx.Scale.x > 0.01f) {
                tx.Scale = glm::vec3(1.20f);
            }
            // Promote designated successor to active protagonist role if present in cast
            const std::string& succ_name = asset.narrative_matrix.cast_roster.designated_successor_name;
            if (!succ_name.empty() && tag_comp.Tag == succ_name && tx.Scale.x > 0.01f) {
                if (reg.all_of<BGE::CinemaCharacterComponent>(entity)) {
                    auto& succ_cc = reg.get<BGE::CinemaCharacterComponent>(entity);
                    succ_cc.Role = "protagonist";
                    tx.Scale = glm::vec3(1.15f);
                }
            }
        }
    }

    static void Update(
        BGE::Scene& scene,
        const CinemaNpcController& protag_ai,
        const CinemaNpcController& antag_ai,
        float dt,
        bool live_scene
    ) {
        std::lock_guard lock(scene.Mutex());
        auto& reg = scene.Registry();

        auto cinema_view = reg.view<BGE::CinemaCharacterComponent, BGE::TransformComponent>();
        for (auto [entity, cc, tx] : cinema_view.each()) {
            if (cc.SyncWithLiveServer && live_scene) {
                const auto& src = (cc.Role == "antagonist") ? antag_ai.GetState() : protag_ai.GetState();
                cc.Openness = src.ocean.openness;
                cc.Conscientiousness = src.ocean.conscientiousness;
                cc.Extraversion = src.ocean.extraversion;
                cc.Agreeableness = src.ocean.agreeableness;
                cc.Neuroticism = src.ocean.neuroticism;
                cc.AllowLethalResolution = src.allow_lethal_resolution;
            }
        }

        for (auto [self, self_cc, self_tx] : cinema_view.each()) {
            if (!(self_tx.Scale.x > 0.01f)) continue;

            entt::entity best_target = entt::null;
            float best_dist = 1e9f;

            for (auto [cand, cand_cc, cand_tx] : cinema_view.each()) {
                if (cand == self) continue;
                if (!(cand_tx.Scale.x > 0.01f)) continue;
                if (cand_cc.Role == self_cc.Role && self_cc.Role != "custom") continue;

                float d = glm::length(cand_tx.Position - self_tx.Position);
                if (!(d >= best_dist)) {
                    best_dist = d;
                    best_target = cand;
                }
            }

            if (best_target == entt::null) continue;
            auto& target_tx = cinema_view.get<BGE::TransformComponent>(best_target);
            const auto& target_cc = cinema_view.get<BGE::CinemaCharacterComponent>(best_target);

            glm::vec3 delta = target_tx.Position - self_tx.Position;
            float dist = glm::length(delta);
            glm::vec3 dir = (dist > 0.001f) ? (delta / dist) : glm::vec3(0.0f, 0.0f, 1.0f);

            float proximity_vuln = std::clamp(1.0f - (dist / 25.0f), 0.1f, 1.0f);
            float threat = 1.0f - target_cc.Agreeableness;

            auto decision = EvaluateCustomOcean(self_cc, proximity_vuln, threat);
            ApplyNpcAction(self_tx, target_tx, dir, dist, decision, self_cc, dt);
        }

        // Entities that are only recognised by name ("PlayerHero", "SeekerDrone") are directed while
        // GenerativeCinema is connected. Without it they belong to the game's own scripts.
        if (!live_scene) return;

        entt::entity protag_entity = entt::null;
        entt::entity antag_entity = entt::null;
        auto tag_view = reg.view<BGE::TagComponent, BGE::TransformComponent>();
        for (auto [entity, tag_comp, tx] : tag_view.each()) {
            if (reg.all_of<BGE::CinemaCharacterComponent>(entity)) continue;
            if (tag_comp.Tag == "Protagonist" || tag_comp.Tag == "PlayerHero") protag_entity = entity;
            else if (tag_comp.Tag == "Antagonist" || tag_comp.Tag == "SeekerDrone") antag_entity = entity;
        }

        if (protag_entity != entt::null && antag_entity != entt::null) {
            auto& p_tx = tag_view.get<BGE::TransformComponent>(protag_entity);
            auto& a_tx = tag_view.get<BGE::TransformComponent>(antag_entity);
            glm::vec3 delta = a_tx.Position - p_tx.Position;
            float dist = glm::length(delta);
            glm::vec3 dir = (dist > 0.001f) ? (delta / dist) : glm::vec3(0.0f, 0.0f, 1.0f);
            float vuln = std::clamp(1.0f - (dist / 25.0f), 0.1f, 1.0f);

            BGE::CinemaCharacterComponent p_proxy{
                "protagonist", true, protag_ai.GetState().allow_lethal_resolution,
                protag_ai.GetState().ocean.openness, protag_ai.GetState().ocean.conscientiousness,
                protag_ai.GetState().ocean.extraversion, protag_ai.GetState().ocean.agreeableness,
                protag_ai.GetState().ocean.neuroticism
            };
            BGE::CinemaCharacterComponent a_proxy{
                "antagonist", true, antag_ai.GetState().allow_lethal_resolution,
                antag_ai.GetState().ocean.openness, antag_ai.GetState().ocean.conscientiousness,
                antag_ai.GetState().ocean.extraversion, antag_ai.GetState().ocean.agreeableness,
                antag_ai.GetState().ocean.neuroticism
            };

            ApplyNpcAction(p_tx, a_tx, dir, dist, EvaluateCustomOcean(p_proxy, vuln, 1.0f - a_proxy.Agreeableness), p_proxy, dt);
            ApplyNpcAction(a_tx, p_tx, -dir, dist, EvaluateCustomOcean(a_proxy, vuln, 1.0f - p_proxy.Agreeableness), a_proxy, dt);
        }
    }

    static NpcCombatDecision EvaluateCustomOcean(
        const BGE::CinemaCharacterComponent& cc,
        float target_vulnerability,
        float threat_level
    ) {
        float ruthlessness = 1.0f - cc.Agreeableness;
        float improvisation = 1.0f - cc.Conscientiousness;
        float panic_factor = cc.Neuroticism * threat_level;

        if (panic_factor > 0.80f && !(ruthlessness >= 0.35f)) {
            return NpcCombatDecision::TacticalRetreat;
        }

        float strike_score = (0.55f * ruthlessness) + (0.25f * improvisation) + (0.20f * target_vulnerability);
        if (cc.AllowLethalResolution && strike_score >= 0.55f) {
            return NpcCombatDecision::ExecuteLethalStrike;
        }
        if (strike_score >= 0.35f) {
            return NpcCombatDecision::SuppressiveFire;
        }
        return NpcCombatDecision::HoldFire;
    }

private:
    static void ApplyNpcAction(
        BGE::TransformComponent& self_tx,
        BGE::TransformComponent& target_tx,
        const glm::vec3& to_target,
        float dist,
        NpcCombatDecision decision,
        const BGE::CinemaCharacterComponent& cc,
        float dt
    ) {
        float speed = 2.5f + (cc.Extraversion * 3.5f);
        switch (decision) {
            case NpcCombatDecision::ExecuteLethalStrike:
                if (dist > 1.75f) {
                    self_tx.Position += to_target * (speed * 1.35f * dt);
                } else if (cc.AllowLethalResolution && target_tx.Scale.x > 0.01f) {
                    target_tx.Scale = glm::vec3(0.0f);
                    std::string opp_role = (cc.Role == "protagonist") ? "antagonist" : "protagonist";
                    NotifyCombatHit(cc.Role, opp_role, 1.0f, "EXECUTE_LETHAL_STRIKE");
                }
                break;
            case NpcCombatDecision::SuppressiveFire:
                if (dist > 8.0f) {
                    self_tx.Position += to_target * (speed * 0.85f * dt);
                } else {
                    static float suppress_accum = 0.0f;
                    suppress_accum += dt;
                    if (suppress_accum >= 1.5f) {
                        suppress_accum = 0.0f;
                        std::string opp_role = (cc.Role == "protagonist") ? "antagonist" : "protagonist";
                        NotifyCombatHit(cc.Role, opp_role, 0.15f, "SUPPRESSIVE_FIRE");
                    }
                }
                break;
            case NpcCombatDecision::TacticalRetreat:
                if (!(dist >= 20.0f)) {
                    self_tx.Position -= to_target * (speed * 1.25f * dt);
                }
                break;
            case NpcCombatDecision::HoldFire:
            default:
                break;
        }
    }
};

} // namespace bge::ai
