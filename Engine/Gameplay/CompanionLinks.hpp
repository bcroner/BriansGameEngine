#pragma once
#include "../AI/GenerativeGamingBridge.hpp"
#include "GameplayApi.hpp"

namespace BGE {

// Lets game scripts read the phone gamepad and send story events to GenerativeGaming.
inline void ConnectGenerativeGaming(GameplayApi& api) {
    auto& bridge = BriansEngine::AI::GenerativeGamingBridge::Get();
    api.RemoteMove = [&bridge] {
        const auto s = bridge.GetRemoteInput();
        return RemoteInput{s.moveX, s.moveZ, s.firePressed, s.dashPressed};
    };
    api.RemoteStrike = [&bridge] { return bridge.ConsumeFireTvStrike(); };
    api.Narrative = [&bridge](const std::string& type, const std::string& actor, const std::string& target, float magnitude) {
        bridge.EmitEvent({type, actor, target, magnitude, ""});
    };
}

} // namespace BGE
