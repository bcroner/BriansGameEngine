#include "SceneCommands.hpp"
#include "../ECS/Components.hpp"
#include "../Serialization/PrefabSystem.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <sstream>

namespace BGE {

namespace {

const std::map<std::string, int>& NumberWords() {
    static const std::map<std::string, int> m{{"a", 1}, {"an", 1}, {"one", 1}, {"two", 2}, {"couple", 2}, {"pair", 2}, {"three", 3}, {"few", 3},
        {"four", 4}, {"five", 5}, {"several", 5}, {"six", 6}, {"seven", 7}, {"eight", 8}, {"nine", 9}, {"ten", 10}, {"twelve", 12}, {"dozen", 12}, {"twenty", 20}, {"many", 20}};
    return m;
}
const std::map<std::string, glm::vec3>& Colours() {
    static const std::map<std::string, glm::vec3> m{{"red", {0.9f, 0.12f, 0.1f}}, {"green", {0.15f, 0.75f, 0.25f}}, {"blue", {0.12f, 0.35f, 0.95f}},
        {"yellow", {0.98f, 0.85f, 0.15f}}, {"orange", {0.98f, 0.5f, 0.1f}}, {"purple", {0.55f, 0.2f, 0.85f}}, {"violet", {0.55f, 0.2f, 0.85f}},
        {"pink", {1.0f, 0.4f, 0.7f}}, {"cyan", {0.1f, 0.85f, 0.95f}}, {"teal", {0.05f, 0.6f, 0.6f}}, {"white", {0.95f, 0.95f, 0.95f}},
        {"black", {0.04f, 0.04f, 0.05f}}, {"grey", {0.5f, 0.5f, 0.52f}}, {"gray", {0.5f, 0.5f, 0.52f}}, {"brown", {0.42f, 0.26f, 0.13f}},
        {"gold", {1.0f, 0.77f, 0.34f}}, {"golden", {1.0f, 0.77f, 0.34f}}, {"silver", {0.8f, 0.82f, 0.85f}}};
    return m;
}

std::string Singular(const std::string& w) {
    static const std::map<std::string, std::string> odd{{"boxes", "box"}, {"torches", "torch"}, {"stairs", "stairs"}, {"enemies", "enemy"}, {"npcs", "npc"}, {"fences", "fence"}, {"glass", "glass"}, {"this", "this"}, {"is", "is"}, {"grass", "grass"}};
    if (auto it = odd.find(w); it != odd.end()) return it->second;
    return w.size() > 3 && w.back() == 's' && w[w.size() - 2] != 's' ? w.substr(0, w.size() - 1) : w;
}

struct Words {
    std::vector<std::string> List;
    std::set<std::string> Used;
    bool Has(std::initializer_list<const char*> any) {
        for (const char* a : any) for (const auto& w : List) if (w == a) { Used.insert(w); return true; }
        return false;
    }
    int Index(const char* w) const {
        for (size_t i = 0; i < List.size(); ++i) if (List[i] == w) return static_cast<int>(i);
        return -1;
    }
};

std::optional<float> Number(const std::string& w) {
    if (w.empty()) return std::nullopt;
    char* end = nullptr;
    const float f = std::strtof(w.c_str(), &end);
    // "5m" is fine; words such as "inf" and "nan" are not numbers here.
    if (end == w.c_str() || !std::isfinite(f) || !(std::isdigit(static_cast<unsigned char>(w[0])) || w[0] == '-' || w[0] == '.')) return std::nullopt;
    return f;
}

Words Tokenise(const std::string& text) {
    Words out;
    std::string cur;
    auto flush = [&] { if (!cur.empty()) out.List.push_back(Number(cur) ? cur : Singular(cur)); cur.clear(); };
    for (size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        const bool sign = c == '-' && cur.empty() && i + 1 < text.size() && std::isdigit(static_cast<unsigned char>(text[i + 1]));
        const bool point = c == '.' && !cur.empty() && std::isdigit(static_cast<unsigned char>(cur.back())) && i + 1 < text.size() && std::isdigit(static_cast<unsigned char>(text[i + 1]));
        if (std::isalnum(c) || sign || point) cur += static_cast<char>(std::tolower(c));
        else flush();
    }
    flush();
    return out;
}

// Splits on "then", ";", newlines, and on "and"/"," when a new instruction or object follows.
std::vector<std::string> SplitInstructions(const std::string& prompt) {
    std::string s;
    for (char c : prompt) s += static_cast<char>(c == '\n' || c == ';' ? '|' : std::tolower(static_cast<unsigned char>(c)));
    auto replaceAll = [&s](const std::string& from, const std::string& to) {
        for (size_t p = 0; (p = s.find(from, p)) != std::string::npos; p += to.size()) s.replace(p, from.size(), to);
    };
    replaceAll(" and then ", "|");
    replaceAll(" then ", "|");
    replaceAll(" and ", "|");
    replaceAll(". ", "|");
    // Commas separate instructions, except between the numbers of a position.
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] != ',') continue;
        size_t n = i + 1;
        while (n < s.size() && s[n] == ' ') ++n;
        const bool numeric = n < s.size() && (std::isdigit(static_cast<unsigned char>(s[n])) || s[n] == '-') && i > 0 && std::isdigit(static_cast<unsigned char>(s[i - 1]));
        s[i] = numeric ? ' ' : '|';
    }
    std::vector<std::string> out;
    std::stringstream ss(s);
    for (std::string part; std::getline(ss, part, '|');) if (part.find_first_not_of(" \t.!") != std::string::npos) out.push_back(part);
    return out;
}

struct Request {
    std::string Kind;
    int Count = 1;
    bool CountGiven = false;
    float Size = 1.0f;
    std::optional<glm::vec3> Position;
    std::optional<glm::vec3> Colour;
    std::optional<float> Metallic, Roughness;
    std::optional<RigidBodyComponent::BodyType> Body;
    std::string Layout; // row, circle, grid, stack
    float Spacing = 0.0f;
};

const std::map<std::string, std::string>& Kinds() {
    static const std::map<std::string, std::string> m{
        {"cube", "cube"}, {"box", "cube"}, {"block", "cube"}, {"crate", "cube"}, {"object", "cube"}, {"sphere", "sphere"}, {"ball", "sphere"}, {"orb", "sphere"},
        {"capsule", "capsule"}, {"pill", "capsule"}, {"light", "light"}, {"lamp", "light"}, {"spotlight", "spotlight"}, {"neon", "light"},
        {"tower", "tower"}, {"stack", "tower"}, {"wall", "wall"}, {"fence", "wall"}, {"floor", "floor"}, {"ground", "floor"}, {"platform", "floor"},
        {"pyramid", "pyramid"}, {"stairs", "stairs"}, {"staircase", "stairs"}, {"ramp", "ramp"}, {"room", "room"}, {"house", "room"}, {"arena", "room"},
        {"tree", "tree"}, {"forest", "forest"}, {"fire", "fire"}, {"campfire", "fire"}, {"torch", "fire"}, {"smoke", "smoke"}, {"spark", "sparks"},
        {"npc", "npc"}, {"agent", "npc"}, {"character", "npc"}, {"guard", "npc"}, {"enemy", "enemy"}, {"drone", "enemy"}};
    return m;
}

Request Parse(Words& w) {
    Request r;
    for (const auto& word : w.List) // "neon light" and "stack of boxes" name two kinds; the more specific one wins
        if (auto it = Kinds().find(word); it != Kinds().end()) {
            w.Used.insert(word);
            if (r.Kind.empty() || (r.Kind == "cube" && it->second != "cube")) r.Kind = it->second;
        }

    const int at = w.Index("at");
    int positionEnd = -1;
    if (at >= 0) {
        std::vector<float> n;
        size_t i = static_cast<size_t>(at) + 1;
        for (; i < w.List.size() && n.size() < 3; ++i) {
            if (w.List[i] == "x" || w.List[i] == "y" || w.List[i] == "z") continue;
            const auto v = Number(w.List[i]);
            if (!v) break;
            n.push_back(std::clamp(*v, -10000.0f, 10000.0f));
        }
        if (n.size() == 3) r.Position = glm::vec3(n[0], n[1], n[2]);
        else if (n.size() == 2) r.Position = glm::vec3(n[0], 0.0f, n[1]);
        if (r.Position) positionEnd = static_cast<int>(i);
    }
    for (size_t i = 0; i < w.List.size(); ++i) {
        if (at >= 0 && static_cast<int>(i) > at && static_cast<int>(i) < positionEnd) continue;
        const bool spacing = i > 0 && (w.List[i - 1] == "spacing" || w.List[i - 1] == "apart");
        if (const auto v = Number(w.List[i])) {
            if (spacing || (i + 1 < w.List.size() && w.List[i + 1] == "apart")) r.Spacing = std::clamp(*v, 0.0f, 100.0f);
            else if (!r.CountGiven) { r.Count = std::clamp(static_cast<int>(std::clamp(*v, 0.0f, 1000.0f)), 1, 200); r.CountGiven = true; }
        } else if (auto it = NumberWords().find(w.List[i]); it != NumberWords().end() && it->second > 1 && !r.CountGiven) {
            r.Count = it->second;
            r.CountGiven = true;
        }
    }
    if (w.Has({"tiny"})) r.Size = 0.35f;
    else if (w.Has({"small", "little"})) r.Size = 0.6f;
    else if (w.Has({"huge", "giant", "massive"})) r.Size = 3.5f;
    else if (w.Has({"big", "large", "tall"})) r.Size = 2.0f;
    for (const auto& [name, c] : Colours()) if (w.Has({name.c_str()})) r.Colour = c;
    if (w.Has({"metal", "metallic", "steel", "chrome", "gold", "golden", "silver"})) { r.Metallic = 0.95f; r.Roughness = 0.2f; }
    if (w.Has({"shiny", "glossy", "polished"})) r.Roughness = 0.08f;
    if (w.Has({"matte", "rough", "stone", "wooden", "wood"})) { r.Metallic = 0.0f; r.Roughness = 0.9f; }
    if (!r.Colour && w.Has({"wooden", "wood"})) r.Colour = glm::vec3(0.5f, 0.32f, 0.17f);
    if (!r.Colour && w.Has({"stone"})) r.Colour = glm::vec3(0.45f, 0.45f, 0.44f);
    if (w.Has({"static", "fixed", "solid", "immovable"})) r.Body = RigidBodyComponent::BodyType::Static;
    if (w.Has({"dynamic", "physics", "falling", "bouncy", "heavy"})) r.Body = RigidBodyComponent::BodyType::Dynamic;
    if (w.Has({"circle", "ring", "around"})) r.Layout = "circle";
    else if (w.Has({"grid"})) r.Layout = "grid";
    else if (w.Has({"row", "line"})) r.Layout = "row";
    return r;
}

class Builder {
public:
    Builder(Scene& s, SceneCommandResult& r) : m_Scene(s), m_Reg(s.Registry()), m_Result(r) {}

    entt::entity Make(const std::string& name, const glm::vec3& pos, const glm::vec3& scale) {
        const auto e = m_Scene.CreateEntity(name);
        auto& tc = m_Reg.get<TransformComponent>(e);
        tc.Position = pos;
        tc.Scale = scale;
        ++m_Result.Created;
        return e;
    }

    entt::entity Solid(const Request& r, const std::string& name, const glm::vec3& pos, const glm::vec3& scale, const glm::vec3& colour,
                       RigidBodyComponent::BodyType body, const char* mesh = "", float metallic = 0.1f, float roughness = 0.6f) {
        const auto e = Make(name, pos, scale);
        auto& mc = m_Reg.emplace<MeshRendererComponent>(e);
        mc.AssetPath = mesh;
        mc.BaseColor = glm::vec4(r.Colour.value_or(colour), 1.0f);
        mc.Metallic = r.Metallic.value_or(metallic);
        mc.Roughness = r.Roughness.value_or(roughness);
        auto& rb = m_Reg.emplace<RigidBodyComponent>(e);
        rb.Type = r.Body.value_or(body);
        rb.BoxHalfExtents = scale * 0.5f;
        return e;
    }

    // Where item i of n goes for the requested arrangement.
    static glm::vec3 Place(const Request& r, int i, int n, float gap, const glm::vec3& centre) {
        if (r.Spacing > 0.0f) gap = r.Spacing;
        if (n <= 1) return centre;
        if (r.Layout == "circle") {
            const float a = 6.2831853f * i / n;
            const float radius = std::max(2.0f, gap * n / 6.2831853f);
            return centre + glm::vec3(std::cos(a) * radius, 0.0f, std::sin(a) * radius);
        }
        if (r.Layout == "grid" || (r.Layout.empty() && n > 8)) {
            const int cols = static_cast<int>(std::ceil(std::sqrt(static_cast<float>(n))));
            const int rows = (n + cols - 1) / cols;
            return centre + glm::vec3((i % cols - (cols - 1) * 0.5f) * gap, 0.0f, (i / cols - (rows - 1) * 0.5f) * gap);
        }
        return centre + glm::vec3((i - (n - 1) * 0.5f) * gap, 0.0f, 0.0f);
    }

    Scene& m_Scene;
    entt::registry& m_Reg;
    SceneCommandResult& m_Result;
};

std::string Plural(int n, const std::string& s) { return std::to_string(n) + " " + s + (n == 1 ? "" : "s"); }

bool Create(Builder& b, const Request& r, std::string& message) {
    using Body = RigidBodyComponent::BodyType;
    const float s = r.Size;
    const int n = r.Count;
    const glm::vec3 at = r.Position.value_or(glm::vec3(0.0f));
    auto suffix = [&](int i) { return "_" + std::to_string(i + 1); };

    if (r.Kind == "cube" || r.Kind == "sphere" || r.Kind == "capsule") {
        const char* mesh = r.Kind == "sphere" ? "Primitives/Sphere" : r.Kind == "capsule" ? "Primitives/Capsule" : "";
        const char* name = r.Kind == "sphere" ? "AI_Sphere" : r.Kind == "capsule" ? "AI_Capsule" : "AI_Object";
        const glm::vec3 base = at + glm::vec3(0.0f, r.Position ? 0.0f : 0.5f * s + 1.0f, 0.0f);
        for (int i = 0; i < n; ++i)
            b.Solid(r, n == 1 ? name : name + suffix(i), Builder::Place(r, i, n, 1.6f * s, base), glm::vec3(s) * (r.Kind == "capsule" ? glm::vec3(1, 2, 1) : glm::vec3(1)),
                    {0.3f, 0.85f, 0.65f}, Body::Dynamic, mesh);
        message = "Added " + Plural(n, r.Kind);
    } else if (r.Kind == "light" || r.Kind == "spotlight") {
        static const glm::vec3 neon[] = {{1.0f, 0.25f, 0.5f}, {0.2f, 0.9f, 1.0f}, {1.0f, 0.85f, 0.2f}, {0.5f, 0.3f, 1.0f}, {0.3f, 1.0f, 0.5f}};
        const int count = r.CountGiven ? std::min(n, 8) : 1;
        const glm::vec3 base = r.Position.value_or(glm::vec3(0.0f, r.Kind == "spotlight" ? 6.0f : 2.5f, 0.0f));
        for (int i = 0; i < count; ++i) {
            const auto e = b.Make((r.Kind == "spotlight" ? "AI_SpotLight" : "AI_NeonLight") + suffix(i), Builder::Place(r, i, count, 4.0f, base), glm::vec3(1.0f));
            auto& lc = b.m_Reg.emplace<LightComponent>(e);
            lc.Type = r.Kind == "spotlight" ? LightComponent::LightType::Spot : LightComponent::LightType::Point;
            lc.Color = r.Colour.value_or(neon[i % 5]);
            lc.Intensity = 6.5f * s;
            lc.Range = 14.0f * std::max(1.0f, s);
        }
        message = "Added " + Plural(count, r.Kind) + (n > 8 ? " (the renderer supports 8)" : "");
    } else if (r.Kind == "tower") {
        const int h = r.CountGiven ? std::min(n, 60) : 5;
        const glm::vec3 base = r.Position.value_or(glm::vec3(0.0f, 0.0f, -2.5f));
        for (int i = 0; i < h; ++i)
            b.Solid(r, "AI_TowerBlock" + suffix(i), base + glm::vec3(0.0f, (0.5f + i * 1.001f) * s, 0.0f), glm::vec3(s),
                    {0.95f, 0.65f - 0.45f * i / std::max(1, h - 1), 0.2f}, Body::Dynamic, "", 0.85f, 0.2f);
        message = "Built a tower " + std::to_string(h) + " blocks high";
    } else if (r.Kind == "wall") {
        const int count = r.CountGiven ? std::min(n, 40) : 1;
        for (int i = 0; i < count; ++i)
            b.Solid(r, "AI_Wall" + suffix(i), Builder::Place(r, i, count, 6.2f * s, at) + glm::vec3(0.0f, 1.25f * s, 0.0f), glm::vec3(6.0f, 2.5f, 0.4f) * s, {0.6f, 0.58f, 0.55f}, Body::Static);
        message = "Added " + Plural(count, "wall");
    } else if (r.Kind == "floor") {
        b.Solid(r, "AI_Floor", at + glm::vec3(0.0f, -0.25f, 0.0f), glm::vec3(20.0f * s, 0.5f, 20.0f * s), {0.35f, 0.37f, 0.4f}, Body::Static);
        message = "Added a floor";
    } else if (r.Kind == "pyramid") {
        const int levels = r.CountGiven ? std::min(n, 10) : 4;
        int i = 0;
        for (int l = 0; l < levels; ++l) for (int x = 0; x < levels - l; ++x) for (int z = 0; z < levels - l; ++z)
            b.Solid(r, "AI_PyramidBlock" + suffix(i++), at + glm::vec3(x - (levels - l - 1) * 0.5f, 0.5f + l * 1.001f, z - (levels - l - 1) * 0.5f) * 1.0f * s,
                    glm::vec3(0.98f * s, s, 0.98f * s), {0.85f, 0.72f, 0.45f}, Body::Dynamic);
        message = "Built a pyramid with " + std::to_string(levels) + " levels";
    } else if (r.Kind == "stairs") {
        const int steps = r.CountGiven ? std::min(n, 60) : 8;
        for (int i = 0; i < steps; ++i) {
            const float h = (i + 1) * 0.25f * s;
            b.Solid(r, "AI_Step" + suffix(i), at + glm::vec3(0.0f, h * 0.5f, -i * 0.5f * s), {2.5f * s, h, 0.5f * s}, {0.55f, 0.55f, 0.58f}, Body::Static);
        }
        message = "Built a staircase with " + std::to_string(steps) + " steps";
    } else if (r.Kind == "ramp") {
        const auto e = b.Solid(r, "AI_Ramp", at + glm::vec3(0.0f, 0.9f * s, 0.0f), glm::vec3(3.0f, 0.3f, 6.0f) * s, {0.55f, 0.55f, 0.58f}, Body::Static);
        b.m_Reg.get<TransformComponent>(e).Rotation.x = 17.0f;
        message = "Added a ramp";
    } else if (r.Kind == "room") {
        const float w = 10.0f * s, h = 3.0f * s, t = 0.3f;
        Request f = r;
        f.Colour.reset();
        b.Solid(f, "AI_RoomFloor", at + glm::vec3(0, -0.15f, 0), {w, 0.3f, w}, {0.35f, 0.33f, 0.31f}, Body::Static);
        b.Solid(r, "AI_RoomWall_N", at + glm::vec3(0, h / 2, -w / 2), {w, h, t}, {0.75f, 0.73f, 0.7f}, Body::Static);
        b.Solid(r, "AI_RoomWall_E", at + glm::vec3(w / 2, h / 2, 0), {t, h, w}, {0.75f, 0.73f, 0.7f}, Body::Static);
        b.Solid(r, "AI_RoomWall_W", at + glm::vec3(-w / 2, h / 2, 0), {t, h, w}, {0.75f, 0.73f, 0.7f}, Body::Static);
        // The south side gets a doorway in the middle.
        b.Solid(r, "AI_RoomWall_S1", at + glm::vec3(-w * 0.3f, h / 2, w / 2), {w * 0.4f, h, t}, {0.75f, 0.73f, 0.7f}, Body::Static);
        b.Solid(r, "AI_RoomWall_S2", at + glm::vec3(w * 0.3f, h / 2, w / 2), {w * 0.4f, h, t}, {0.75f, 0.73f, 0.7f}, Body::Static);
        message = "Built a room with a doorway";
    } else if (r.Kind == "tree" || r.Kind == "forest") {
        const int count = r.Kind == "forest" && !r.CountGiven ? 16 : n;
        Request trunk = r, leaves = r;
        trunk.Colour = glm::vec3(0.36f, 0.24f, 0.14f);
        for (int i = 0; i < count; ++i) {
            // A fixed scatter pattern keeps the result repeatable.
            const float jx = std::sin(i * 12.9898f), jz = std::sin(i * 78.233f), k = s * (1.0f + 0.25f * std::sin(i * 37.7f));
            glm::vec3 p = Builder::Place(r, i, count, 3.0f * s, at);
            if (count > 1 && r.Layout.empty()) p += glm::vec3(jx, 0.0f, jz) * 0.9f * s;
            b.Solid(trunk, "AI_TreeTrunk" + suffix(i), p + glm::vec3(0, 0.9f * k, 0), {0.3f * k, 1.8f * k, 0.3f * k}, {}, Body::Static, "", 0.0f, 0.95f);
            const auto top = b.Make("AI_TreeTop" + suffix(i), p + glm::vec3(0, 2.6f * k, 0), glm::vec3(2.0f, 2.3f, 2.0f) * k);
            auto& mc = b.m_Reg.emplace<MeshRendererComponent>(top);
            mc.AssetPath = "Primitives/Sphere";
            mc.BaseColor = glm::vec4(leaves.Colour.value_or(glm::vec3(0.18f, 0.45f + 0.1f * jx, 0.16f)), 1.0f);
            mc.Metallic = 0.0f;
            mc.Roughness = 0.95f;
        }
        message = "Planted " + Plural(count, "tree");
    } else if (r.Kind == "fire" || r.Kind == "smoke" || r.Kind == "sparks") {
        for (int i = 0; i < std::min(n, 40); ++i) {
            const auto e = b.Make((r.Kind == "fire" ? "AI_Fire" : r.Kind == "smoke" ? "AI_Smoke" : "AI_Sparks") + suffix(i), Builder::Place(r, i, n, 2.5f, at + glm::vec3(0, 0.1f, 0)), glm::vec3(1.0f));
            auto& pe = b.m_Reg.emplace<ParticleEmitterComponent>(e);
            pe.Style = r.Kind == "fire" ? ParticleEmitterComponent::Preset::Fire : r.Kind == "smoke" ? ParticleEmitterComponent::Preset::Smoke : ParticleEmitterComponent::Preset::Sparks;
            pe.PointSize *= s;
            pe.EmitRate *= std::max(1.0f, s);
        }
        message = "Added " + Plural(std::min(n, 40), r.Kind + " emitter");
    } else if (r.Kind == "npc" || r.Kind == "enemy") {
        for (int i = 0; i < n; ++i) {
            const auto e = b.Make((r.Kind == "enemy" ? "AI_Enemy" : "AI_NPC") + suffix(i), Builder::Place(r, i, n, 1.8f * s, at + glm::vec3(0, 0.9f * s, 0)), glm::vec3(0.7f, 1.8f, 0.7f) * s);
            auto& mc = b.m_Reg.emplace<MeshRendererComponent>(e);
            mc.AssetPath = "Primitives/Capsule";
            mc.BaseColor = glm::vec4(r.Colour.value_or(r.Kind == "enemy" ? glm::vec3(0.95f, 0.22f, 0.28f) : glm::vec3(0.2f, 0.85f, 0.45f)), 1.0f);
            b.m_Reg.emplace<NavAgentComponent>(e).WaypointIndex = i % 4;
            if (r.Kind == "enemy") b.m_Reg.get<TagComponent>(e).Group = "Enemy";
        }
        message = "Added " + Plural(n, r.Kind == "enemy" ? "patrolling drone" : "patrolling NPC");
    } else {
        return false;
    }
    return true;
}

// Entities whose name, group or kind matches one of the words.
std::vector<entt::entity> Match(Scene& scene, const Words& w) {
    auto& reg = scene.Registry();
    std::vector<entt::entity> out;
    const bool everything = std::any_of(w.List.begin(), w.List.end(), [](const auto& x) { return x == "everything" || x == "scene"; });
    static const std::set<std::string> skip{"a", "an", "the", "all", "every", "of", "to", "in", "make", "remove", "delete", "clear", "paint", "colour", "color", "turn", "destroy", "ai", "object", "metal", "metallic", "please", "it"};
    std::vector<entt::entity> all;
    for (auto e : reg.view<TagComponent>()) all.push_back(e);
    for (auto e : all) {
        if (everything) { out.push_back(e); continue; }
        const auto& tag = reg.get<TagComponent>(e);
        Words name = Tokenise(tag.Tag + " " + tag.Group);
        std::string joined;
        for (const auto& p : name.List) joined += p;
        bool hit = false;
        for (const auto& word : w.List) {
            if (skip.contains(word) || Colours().contains(word) || Number(word) || word.size() < 3) continue;
            hit = hit || joined.find(word) != std::string::npos;
            const auto kind = Kinds().find(word);
            if (kind == Kinds().end()) continue;
            if (kind->second == "light") hit = hit || reg.all_of<LightComponent>(e);
            if (kind->second == "npc") hit = hit || reg.all_of<NavAgentComponent>(e);
            if (kind->second == "cube" && word != "object") {
                const auto* mc = reg.try_get<MeshRendererComponent>(e);
                hit = hit || (mc && mc->AssetPath.empty() && joined.find("aiobject") != std::string::npos);
            }
        }
        if (hit) out.push_back(e);
    }
    return out;
}

bool ApplySky(Scene& scene, Words& w, std::string& message) {
    auto& env = scene.Environment();
    if (w.Has({"night", "midnight", "dark"})) {
        env.AmbientLight = {0.05f, 0.06f, 0.11f}; env.LightColor = {0.45f, 0.55f, 0.9f}; env.LightIntensity = 0.25f; env.LightDirection = {-0.3f, -1.0f, -0.5f};
        message = "Set the scene to night";
    } else if (w.Has({"sunset", "dusk", "dawn", "sunrise"})) {
        env.AmbientLight = {0.2f, 0.16f, 0.18f}; env.LightColor = {1.0f, 0.55f, 0.28f}; env.LightIntensity = 1.1f; env.LightDirection = {-1.0f, -0.35f, -0.3f};
        message = "Set the scene to sunset";
    } else if (w.Has({"day", "noon", "daytime", "sunny"})) {
        env = SceneEnvironment{};
        message = "Set the scene to day";
    } else if (w.Has({"brighter"})) {
        env.LightIntensity = std::min(env.LightIntensity * 1.4f, 10.0f); env.AmbientLight = glm::min(env.AmbientLight * 1.3f, glm::vec3(1.0f));
        message = "Made the scene brighter";
    } else if (w.Has({"darker", "dimmer"})) {
        env.LightIntensity *= 0.7f; env.AmbientLight *= 0.75f;
        message = "Made the scene darker";
    } else return false;
    return true;
}

} // namespace

std::string SceneCommandResult::Summary() const {
    std::string s;
    for (const auto& m : Messages) s += (s.empty() ? "" : "; ") + m;
    for (const auto& m : NotUnderstood) s += (s.empty() ? "" : "; ") + std::string("Did not understand \"") + m + "\"";
    return s.empty() ? "Nothing to do" : s;
}

const char* SceneCommands::Help() {
    return "Try: 'spawn 3 neon lights', 'build a red metal tower 8 high at 5 0 0', '12 blue spheres in a circle', "
           "'forest', 'room and 4 enemies', 'make the tower gold', 'delete all lights', 'sunset'";
}

SceneCommandResult SceneCommands::Execute(Scene& scene, const std::string& prompt) {
    std::lock_guard lock(scene.Mutex());
    SceneCommandResult result;
    auto& reg = scene.Registry();
    for (const auto& text : SplitInstructions(prompt.substr(0, 2000))) {
        Words w = Tokenise(text);
        if (w.List.empty()) continue;
        std::string message;
        std::string trimmed = text.substr(text.find_first_not_of(' '));

        if (w.Has({"delete", "remove", "clear", "destroy"})) {
            const auto hits = Match(scene, w);
            for (auto e : hits) reg.destroy(e);
            result.Removed += static_cast<int>(hits.size());
            if (hits.empty()) result.NotUnderstood.push_back(trimmed + " (nothing matches)");
            else result.Messages.push_back("Removed " + Plural(static_cast<int>(hits.size()), hits.size() == 1 ? "entity" : "entitie"));
            continue;
        }
        const bool creates = w.Has({"add", "spawn", "create", "build", "place", "put", "generate", "plant"});
        if (!creates && ApplySky(scene, w, message)) { result.Messages.push_back(message); ++result.Changed; continue; }

        // "make the tower gold" edits; "make a gold tower" creates.
        const bool edits = !creates && (w.Has({"paint", "colour", "color", "turn"}) || (w.Has({"make"}) && w.Index("the") >= 0) || w.Has({"bigger", "smaller"}));
        Request r = Parse(w);
        if (edits) {
            const auto hits = Match(scene, w);
            const float scale = w.Has({"bigger", "larger"}) ? 1.5f : w.Has({"smaller"}) ? 1.0f / 1.5f : r.Size;
            int changed = 0;
            for (auto e : hits) {
                bool did = false;
                if (auto* mc = reg.try_get<MeshRendererComponent>(e)) {
                    if (r.Colour) { mc->BaseColor = glm::vec4(*r.Colour, mc->BaseColor.a); did = true; }
                    if (r.Metallic) { mc->Metallic = *r.Metallic; did = true; }
                    if (r.Roughness) { mc->Roughness = *r.Roughness; did = true; }
                }
                if (auto* lc = reg.try_get<LightComponent>(e); lc && r.Colour) { lc->Color = *r.Colour; did = true; }
                if (scale != 1.0f) {
                    reg.get<TransformComponent>(e).Scale *= scale;
                    if (auto* rb = reg.try_get<RigidBodyComponent>(e)) rb->BoxHalfExtents *= scale;
                    did = true;
                }
                changed += did;
            }
            result.Changed += changed;
            if (changed) result.Messages.push_back("Changed " + Plural(changed, changed == 1 ? "entity" : "entitie"));
            else result.NotUnderstood.push_back(trimmed);
            continue;
        }
        Builder b(scene, result);
        if (!r.Kind.empty() && Create(b, r, message)) result.Messages.push_back(message);
        else result.NotUnderstood.push_back(trimmed);
    }
    return result;
}

} // namespace BGE
