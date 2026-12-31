#pragma once
// Offline natural-language scene editing: "build a red metal tower 8 high at 5 0 0 and add 3 lights".
// It is a grammar, not a language model, so it needs no network or API key and always does the
// same thing for the same words.
#include "../ECS/Scene.hpp"
#include <string>
#include <vector>

namespace BGE {

struct SceneCommandResult {
    int Created = 0, Removed = 0, Changed = 0;
    std::vector<std::string> Messages;       // what was done, one line per instruction
    std::vector<std::string> NotUnderstood;  // instructions that were skipped

    bool Ok() const { return NotUnderstood.empty() && !Messages.empty(); }
    std::string Summary() const;
};

class SceneCommands {
public:
    static SceneCommandResult Execute(Scene& scene, const std::string& prompt);
    static const char* Help();
};

} // namespace BGE
