#pragma once
#include <GLFW/glfw3.h>
#include <cctype>
#include <map>
#include <string>

namespace BGE::Platform {

// Key names used by Lua and C#: letters and digits as written, plus the names below.
inline int KeyFromName(const std::string& name) {
    if (name.size() == 1 && std::isalnum(static_cast<unsigned char>(name[0]))) return std::toupper(static_cast<unsigned char>(name[0]));
    static const std::map<std::string, int> keys{
        {"Space", GLFW_KEY_SPACE}, {"Enter", GLFW_KEY_ENTER}, {"Escape", GLFW_KEY_ESCAPE}, {"Tab", GLFW_KEY_TAB}, {"Backspace", GLFW_KEY_BACKSPACE},
        {"LeftShift", GLFW_KEY_LEFT_SHIFT}, {"RightShift", GLFW_KEY_RIGHT_SHIFT}, {"LeftControl", GLFW_KEY_LEFT_CONTROL}, {"RightControl", GLFW_KEY_RIGHT_CONTROL},
        {"LeftAlt", GLFW_KEY_LEFT_ALT}, {"RightAlt", GLFW_KEY_RIGHT_ALT}, {"Up", GLFW_KEY_UP}, {"Down", GLFW_KEY_DOWN}, {"Left", GLFW_KEY_LEFT}, {"Right", GLFW_KEY_RIGHT}};
    const auto it = keys.find(name);
    return it == keys.end() ? GLFW_KEY_UNKNOWN : it->second;
}

inline bool IsKeyDown(GLFWwindow* window, const std::string& name) {
    const int key = KeyFromName(name);
    return key != GLFW_KEY_UNKNOWN && glfwGetKey(window, key) == GLFW_PRESS;
}

} // namespace BGE::Platform
