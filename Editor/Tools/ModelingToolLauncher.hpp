#pragma once
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace bge {

class ModelingToolLauncher {
public:
    static std::string ResolveExecutablePath() {
        namespace fs = std::filesystem;
#ifdef _WIN32
        const std::string bin_name = "bwgf_modeler.exe";
#else
        const std::string bin_name = "bwgf_modeler";
#endif
        std::vector<fs::path> candidates = {
            fs::current_path() / bin_name,
            fs::current_path() / "build" / bin_name,
            fs::current_path() / "build" / "tools" / "BWGF3DModelingTool" / bin_name,
            fs::current_path() / "tools" / "BWGF3DModelingTool" / "build" / bin_name,
            fs::current_path().parent_path() / "bcroner-BWGF3DModelingTool" / "build" / bin_name,
            fs::current_path().parent_path() / "BWGF3DModelingTool" / "build" / bin_name
        };

#ifdef BWGF_MODELER_EXE_PATH
        candidates.insert(candidates.begin(), fs::path(BWGF_MODELER_EXE_PATH));
#endif

        for (const auto& p : candidates) {
            std::error_code ec;
            if (fs::exists(p, ec) && fs::is_regular_file(p, ec)) {
                return fs::canonical(p, ec).string();
            }
        }
        return {};
    }

    static bool Launch(std::string& status_out) {
        std::string exe = ResolveExecutablePath();
        if (exe.empty()) {
            status_out = "bwgf_modeler binary not found. Enable -DBGE_BUILD_MODELING_TOOL=ON or build BWGF3DModelingTool.";
            return false;
        }

#ifdef _WIN32
        std::string cmd = "start \"BWGF3DModelingTool\" \"" + exe + "\"";
#else
        std::string cmd = "\"" + exe + "\" >/dev/null 2>&1 &";
#endif
        int rc = std::system(cmd.c_str());
        if (rc == 0) {
            status_out = "Launched BWGF3DModelingTool: " + exe;
            return true;
        }
        status_out = "Failed to spawn BWGF3DModelingTool (code " + std::to_string(rc) + ")";
        return false;
    }
};

} // namespace bge
