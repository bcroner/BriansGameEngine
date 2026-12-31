#pragma once
// The single place that knows how components map to JSON. Scenes, prefabs and the editor's
// Play/Stop snapshot all go through it, so a new component only has to be added here.
#include "../ECS/Scene.hpp"
#include <nlohmann/json.hpp>
#include <string>

namespace BGE {

// Every persistent component on the entity. Runtime state (body ids, playback flags) is skipped.
nlohmann::json EntityToJson(const entt::registry& reg, entt::entity e);

// Adds or updates components from JSON. Accepts the current layout as well as the two older ones
// used by the hand-written Sandbox files ("transform"/"mesh" objects and flat "position" keys).
// Missing or malformed fields keep their defaults.
void ApplyEntityJson(entt::registry& reg, entt::entity e, const nlohmann::json& j);

// Removes every component EntityToJson can write, except name and transform.
void RemoveSerializableComponents(entt::registry& reg, entt::entity e);

std::string EntityNameFromJson(const nlohmann::json& j, const std::string& fallback);

nlohmann::json EnvironmentToJson(const SceneEnvironment& env);
void ApplyEnvironmentJson(SceneEnvironment& env, const nlohmann::json& j);

// Finds an asset whether the engine runs from the repo root, a build folder or an exported game,
// and tolerates the web player's absolute "/Sandbox/..." paths. Returns the input if not found.
std::string ResolveAssetPath(const std::string& path);

} // namespace BGE
