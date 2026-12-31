#include "GameExporter.hpp"
#include "../Serialization/ComponentJson.hpp"
#include "../Serialization/SceneSerializer.hpp"
#include <fstream>
#include <map>
#include <set>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace BGE {

namespace {

// Where a file goes inside the export. Paths below a Sandbox folder keep their layout because
// scripts refer to them by that name; anything else is gathered under Assets/.
fs::path ExportedName(const fs::path& source, std::map<std::string, int>& taken) {
    fs::path rel;
    bool inside = false;
    for (const auto& part : source.lexically_normal()) {
        if (part == "Sandbox") { inside = true; rel.clear(); }
        if (inside) rel /= part;
    }
    if (inside) return rel;
    const int n = taken[source.filename().string()]++;
    return fs::path("Assets") / (n == 0 ? source.filename() : fs::path(source.stem().string() + "_" + std::to_string(n) + source.extension().string()));
}

// Rewrites every string that names an existing file and records what to copy.
void CollectFiles(json& j, std::map<fs::path, fs::path>& files, std::map<std::string, int>& taken) {
    if (j.is_structured()) { for (auto& child : j) CollectFiles(child, files, taken); return; }
    if (!j.is_string()) return;
    const std::string text = j.get<std::string>();
    if (text.find('.') == std::string::npos) return;
    std::error_code ec;
    const fs::path source = ResolveAssetPath(text);
    if (!fs::is_regular_file(source, ec)) return;
    const fs::path key = fs::weakly_canonical(source, ec);
    auto it = files.find(key);
    if (it == files.end()) it = files.emplace(key, ExportedName(key, taken)).first;
    j = it->second.generic_string();
}

} // namespace

fs::path FindPlayerExecutable(const fs::path& editorExecutable) {
#ifdef _WIN32
    const char* name = "BriansGamePlayer.exe";
#else
    const char* name = "BriansGamePlayer";
#endif
    std::error_code ec;
    for (const fs::path& dir : {fs::absolute(editorExecutable, ec).parent_path(), fs::current_path(ec), fs::current_path(ec) / "build", fs::current_path(ec) / "build" / "Release"})
        if (fs::is_regular_file(dir / name, ec)) return dir / name;
    return {};
}

ExportResult ExportStandaloneGame(Scene& scene, TerrainSystem* terrain, const fs::path& outDir, const fs::path& playerPath) {
    json root = SceneSerializer(scene, terrain).ToJson();
    std::map<fs::path, fs::path> files;
    std::map<std::string, int> taken;
    CollectFiles(root["Entities"], files, taken);

    try {
        fs::create_directories(outDir);
        // Scripts name prefabs, sounds and scenes in code, so take the whole project folder a script
        // lives in (for example Sandbox/ArenaWaveShooter) rather than guessing which ones it uses.
        std::set<fs::path> projects;
        for (const auto& [source, target] : files) {
            const std::string ext = source.extension().string();
            auto part = target.begin();
            if ((ext != ".lua" && ext != ".dll") || *part != "Sandbox" || std::distance(target.begin(), target.end()) < 3) continue;
            fs::path project = source;
            for (auto n = std::distance(target.begin(), target.end()); n > 2; --n) project = project.parent_path();
            projects.insert(project);
        }
        const auto options = fs::copy_options::overwrite_existing;
        for (const auto& project : projects) {
            for (auto it = fs::recursive_directory_iterator(project); it != fs::recursive_directory_iterator(); ++it) {
                const std::string name = it->path().filename().string();
                if (it->is_directory() && (name == "obj" || name.starts_with("."))) { it.disable_recursion_pending(); continue; }
                if (!it->is_regular_file() || it->path().extension() == ".cs" || it->path().extension() == ".csproj") continue;
                const fs::path target = outDir / "Sandbox" / project.filename() / fs::relative(it->path(), project);
                fs::create_directories(target.parent_path());
                fs::copy_file(it->path(), target, options);
                // Files a prefab points at may live in other folders.
                if (it->path().extension() != ".json") continue;
                std::ifstream in(it->path());
                json extra = json::parse(in, nullptr, false);
                if (!extra.is_discarded()) CollectFiles(extra, files, taken);
            }
        }
        for (const auto& [source, target] : files) {
            fs::create_directories((outDir / target).parent_path());
            fs::copy_file(source, outDir / target, options);
            const fs::path config = fs::path(source).replace_extension(".runtimeconfig.json");
            if (source.extension() == ".dll" && fs::exists(config)) fs::copy_file(config, (outDir / target).replace_extension(".runtimeconfig.json"), options);
        }
        std::ofstream out(outDir / "scene.bge.json", std::ios::trunc);
        out << root.dump(2);
        out.flush();
        if (!out.good()) return {false, "Could not write " + (outDir / "scene.bge.json").string()};
        if (!playerPath.empty()) fs::copy_file(playerPath, outDir / playerPath.filename(), options);
    } catch (const fs::filesystem_error& e) {
        return {false, std::string("Export failed: ") + e.what()};
    }
    return {true, "Exported " + std::to_string(files.size()) + " assets to " + outDir.string() + (playerPath.empty() ? " (no player executable found; build BriansGamePlayer)" : "")};
}

} // namespace BGE
