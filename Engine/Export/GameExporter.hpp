#pragma once
#include "../ECS/Scene.hpp"
#include "../World/TerrainSystem.hpp"
#include <filesystem>
#include <string>

namespace BGE {

struct ExportResult {
    bool Ok = false;
    std::string Message;
};

// Packages a scene, everything it refers to and the player executable into one folder that can be
// copied to another machine. Pass an empty playerPath to export only the game data.
ExportResult ExportStandaloneGame(Scene& scene, TerrainSystem* terrain, const std::filesystem::path& outDir, const std::filesystem::path& playerPath);

// The player built alongside this executable, or an empty path.
std::filesystem::path FindPlayerExecutable(const std::filesystem::path& editorExecutable);

} // namespace BGE
