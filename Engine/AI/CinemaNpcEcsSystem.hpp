#pragma once

#include "CinemaNpcController.hpp"
#include "../ECS/Scene.hpp"
#include "../ECS/Components.hpp"
#include <cmath>
#include <string>

namespace bge::ai {

class CinemaNpcEcsSystem {
public:
    static void Update(
        BGE::Scene& scene,
        const CinemaNpcController& protag_ai,
        const CinemaNpcController& antag_ai,
        float dt
    ) {
        auto& reg = scene.Registry();

        entt::entity protag_entity = entt::null;
        entt::entity antag_entity = entt::null;

        auto view = reg.view<BGE::TagComponent, BGE::TransformComponent>();
        for (auto entity : view) {
            const auto& tag = view.get<BGE::TagComponent>(entity).Tag;
            if (tag == "Protagonist" || tag == "PlayerHero") {
                protag_entity = entity;
            } else if (tag == "Antagonist" || tag == "SeekerDrone") {
                antag_entity = entity;
            }
        }

        if (protag_entity == entt::null || antag_entity == entt::null) {
            return;
        }

        auto& p_tx = view.get<BGE::TransformComponent>(protag_entity);
        auto& a_tx = view.get<BGE::TransformComponent>(antag_entity);

        glm::vec3 delta = a_tx.Position - p_tx.Position;
        float dist = glm::length(delta);
        glm::vec3 dir = (dist > 0.001f) ? (delta / dist) : glm::vec3(0.0f, 0.0f, 1.0f);

        // Vulnerability scales up as distance closes; threat scales with opponent's ruthlessness
        float proximity_vuln = std::clamp(1.0f - (dist / 25.0f), 0.1f, 1.0f);
        float p_threat = 1.0f - antag_ai.GetState().ocean.agreeableness;
        float a_threat = 1.0f - protag_ai.GetState().ocean.agreeableness;

        auto p_decision = protag_ai.EvaluateEngagement(proximity_vuln, p_threat);
        auto a_decision = antag_ai.EvaluateEngagement(proximity_vuln, a_threat);

        ApplyNpcAction(reg, protag_entity, p_tx, a_tx, dir, dist, p_decision, protag_ai, dt);
        if (reg.valid(antag_entity)) {
            ApplyNpcAction(reg, antag_entity, a_tx, p_tx, -dir, dist, a_decision, antag_ai, dt);
        }
    }

private:
    static void ApplyNpcAction(
        entt::registry& reg,
        entt::entity self,
        BGE::TransformComponent& self_tx,
        BGE::TransformComponent& target_tx,
        const glm::vec3& to_target,
        float dist,
        NpcCombatDecision decision,
        const CinemaNpcController& ctrl,
        float dt
    ) {
        // Extraversion + low conscientiousness scales movement urgency
        float speed = 2.5f + (ctrl.GetState().ocean.extraversion * 3.5f);

        switch (decision) {
            case NpcCombatDecision::ExecuteLethalStrike:
                if (dist > 1.75f) {
                    self_tx.Position += to_target * (speed * 1.35f * dt);
                } else if (ctrl.GetState().allow_lethal_resolution) {
                    // Terminal lethal elimination without moral guardrails
                    target_tx.Scale = glm::vec3(0.0f);
                }
                break;

            case NpcCombatDecision::SuppressiveFire:
                if (dist > 8.0f) {
                    self_tx.Position += to_target * (speed * 0.85f * dt);
                }
                break;

            case NpcCombatDecision::TacticalRetreat:
                if (dist < 20.0f) {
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
