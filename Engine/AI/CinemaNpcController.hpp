#pragma once

#include "../Cinema/BriansCinemaAssetLoader.hpp"
#include <algorithm>
#include <string>

namespace bge::ai {

enum class NpcCombatDecision {
    HoldFire,
    TacticalRetreat,
    SuppressiveFire,
    ExecuteLethalStrike
};

struct CinemaNpcDirectiveState {
    std::string role;
    bge::cinema::OceanProfile ocean;
    bool allow_lethal_resolution = true;
    std::string world_logic_hash;
};

class CinemaNpcController {
public:
    void BindSceneAsset(const bge::cinema::CinemaSceneAsset& asset, const std::string& role) {
        state_.role = role;
        state_.allow_lethal_resolution = asset.engine_directives.allow_lethal_npc_resolution;
        state_.world_logic_hash = asset.engine_directives.enforce_world_logic_hash;
        if (role == "protagonist") {
            state_.ocean = asset.narrative_matrix.protagonist_ocean;
        } else {
            state_.ocean = asset.narrative_matrix.antagonist_ocean;
        }
    }

    NpcCombatDecision EvaluateEngagement(float target_vulnerability, float threat_level) const {
        float ruthlessness = 1.0f - state_.ocean.agreeableness;
        float improvisation = 1.0f - state_.ocean.conscientiousness;
        float panic_factor = state_.ocean.neuroticism * threat_level;

        if (panic_factor > 0.80f && ruthlessness < 0.35f) {
            return NpcCombatDecision::TacticalRetreat;
        }

        float strike_score = (0.55f * ruthlessness) + (0.25f * improvisation) + (0.20f * target_vulnerability);

        if (state_.allow_lethal_resolution && strike_score >= 0.55f) {
            return NpcCombatDecision::ExecuteLethalStrike;
        }
        if (strike_score >= 0.35f) {
            return NpcCombatDecision::SuppressiveFire;
        }
        return NpcCombatDecision::HoldFire;
    }

    const CinemaNpcDirectiveState& GetState() const { return state_; }

private:
    CinemaNpcDirectiveState state_;
};

} // namespace bge::ai
