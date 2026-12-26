#pragma once
#include "../ECS/Scene.hpp"
#include <sol/sol.hpp>
#include <string>

namespace BGE {

class ScriptEngine {
public:
    explicit ScriptEngine(Scene& scene);
    void Update(float deltaTime);
    bool ExecuteSnippet(const std::string& luaCode);

private:
    Scene& m_Scene;
    sol::state m_Lua;
};

} // namespace BGE
