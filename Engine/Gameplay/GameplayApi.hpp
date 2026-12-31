#pragma once
// What gameplay code can do to the world. Lua and C# are both thin layers over this class, so
// the two languages always have the same features and behave the same way.
#include "../ECS/Scene.hpp"
#include <functional>
#include <glm/glm.hpp>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace BGE {

class PhysicsWorld;
class ParticleSystem;

struct RemoteInput {
    float MoveX = 0.0f, MoveZ = 0.0f;
    bool Fire = false, Dash = false;
};

class GameplayApi {
public:
    explicit GameplayApi(Scene& scene) : m_Scene(scene) {}

    // Optional services. Anything left unset simply does nothing.
    PhysicsWorld* Physics = nullptr;
    ParticleSystem* Particles = nullptr;
    std::function<bool(const std::string& key)> KeyDown;   // "W", "Space", "LeftShift", ...
    std::function<bool(int button)> MouseDown;             // 0 = left, 1 = right, 2 = middle
    std::function<void(const std::string&)> LogSink;
    std::function<RemoteInput()> RemoteMove;               // phone gamepad
    std::function<bool()> RemoteStrike;
    std::function<void(const std::string& type, const std::string& actor, const std::string& target, float magnitude)> Narrative;

    Scene& GetScene() { return m_Scene; }

    entt::entity Spawn(const std::string& name, const glm::vec3& position);
    entt::entity InstantiatePrefab(const std::string& path, const glm::vec3& position);
    void Destroy(entt::entity e);                          // takes effect at the end of the frame
    bool IsAlive(entt::entity e) const;
    std::vector<entt::entity> TakeDestroyed();

    entt::entity FindByName(const std::string& name);
    entt::entity FindByTag(const std::string& tag);        // matches the group, then the name
    int CountWithTag(const std::string& tag);
    std::string Name(entt::entity e) const;
    std::string Tag(entt::entity e) const;                 // group if set, otherwise the name

    glm::vec3 Position(entt::entity e) const;
    void SetPosition(entt::entity e, const glm::vec3& p);
    glm::vec3 Rotation(entt::entity e) const;
    void SetRotation(entt::entity e, const glm::vec3& eulerDeg);
    void SetScale(entt::entity e, const glm::vec3& s);
    glm::vec3 Forward(entt::entity e) const;               // local -Z
    void SetForward(entt::entity e, const glm::vec3& dir);
    void SetColor(entt::entity e, const glm::vec4& rgba);

    void SetVelocity(entt::entity e, const glm::vec3& v);  // entities without a body are moved directly
    glm::vec3 Velocity(entt::entity e) const;
    void ApplyImpulse(entt::entity e, const glm::vec3& impulse);

    void PlayAnimation(entt::entity e, const std::string& clip, float blendSeconds);
    void SpawnParticles(const std::string& preset, const glm::vec3& position, int count);
    void PlaySound(const std::string& path, const glm::vec3& position, float volume);
    void PlayBeep(float hz, float seconds, const glm::vec3& position, float volume);
    void Log(const std::string& message);

    void RequestLoadScene(const std::string& path) { m_PendingScene = path; }
    std::optional<std::string> TakePendingScene() { return std::exchange(m_PendingScene, std::nullopt); }

    void BeginFrame(float dt) { m_FrameDt = dt; }
    void Reset();

private:
    bool Has(entt::entity e) const { return e != entt::null && m_Scene.Registry().valid(e); }
    Scene& m_Scene;
    std::vector<entt::entity> m_Destroyed;
    std::optional<std::string> m_PendingScene;
    float m_FrameDt = 0.0f;
};

} // namespace BGE
