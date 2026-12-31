#include "GameplayApi.hpp"
#include "../Audio/SpatialAudioEngine.hpp"
#include "../ECS/Components.hpp"
#include "../FX/ParticleSystem.hpp"
#include "../Physics/PhysicsWorld.hpp"
#include "../Serialization/ComponentJson.hpp"
#include "../Serialization/PrefabSystem.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>

namespace BGE {

entt::entity GameplayApi::Spawn(const std::string& name, const glm::vec3& position) {
    std::lock_guard lock(m_Scene.Mutex());
    const auto e = m_Scene.CreateEntity(name);
    m_Scene.Registry().get<TransformComponent>(e).Position = position;
    m_Scene.Registry().emplace<MeshRendererComponent>(e);
    return e;
}

entt::entity GameplayApi::InstantiatePrefab(const std::string& path, const glm::vec3& position) {
    const auto e = PrefabSystem::InstantiatePrefab(m_Scene, path, position);
    if (e == entt::null) Log("[Prefab] Could not load " + path);
    return e;
}

void GameplayApi::Destroy(entt::entity e) {
    std::lock_guard lock(m_Scene.Mutex());
    if (Has(e) && std::find(m_Destroyed.begin(), m_Destroyed.end(), e) == m_Destroyed.end()) m_Destroyed.push_back(e);
}

bool GameplayApi::IsAlive(entt::entity e) const {
    return Has(e) && std::find(m_Destroyed.begin(), m_Destroyed.end(), e) == m_Destroyed.end();
}

std::vector<entt::entity> GameplayApi::TakeDestroyed() { return std::exchange(m_Destroyed, {}); }

entt::entity GameplayApi::FindByName(const std::string& name) { return m_Scene.FindEntityByName(name); }

entt::entity GameplayApi::FindByTag(const std::string& tag) {
    std::lock_guard lock(m_Scene.Mutex());
    auto view = m_Scene.Registry().view<TagComponent>();
    for (auto e : view) if (view.get<TagComponent>(e).Group == tag && IsAlive(e)) return e;
    for (auto e : view) if (view.get<TagComponent>(e).Tag == tag && IsAlive(e)) return e;
    return entt::null;
}

int GameplayApi::CountWithTag(const std::string& tag) {
    std::lock_guard lock(m_Scene.Mutex());
    int n = 0;
    for (auto e : m_Scene.Registry().view<TagComponent>()) if (IsAlive(e) && Tag(e) == tag) ++n;
    return n;
}

std::string GameplayApi::Name(entt::entity e) const {
    const auto* t = Has(e) ? m_Scene.Registry().try_get<TagComponent>(e) : nullptr;
    return t ? t->Tag : std::string();
}

std::string GameplayApi::Tag(entt::entity e) const {
    const auto* t = Has(e) ? m_Scene.Registry().try_get<TagComponent>(e) : nullptr;
    return !t ? std::string() : t->Group.empty() ? t->Tag : t->Group;
}

glm::vec3 GameplayApi::Position(entt::entity e) const { return Has(e) ? m_Scene.Registry().get<TransformComponent>(e).Position : glm::vec3(0.0f); }
void GameplayApi::SetPosition(entt::entity e, const glm::vec3& p) { if (Has(e)) m_Scene.Registry().get<TransformComponent>(e).Position = p; }
glm::vec3 GameplayApi::Rotation(entt::entity e) const { return Has(e) ? m_Scene.Registry().get<TransformComponent>(e).Rotation : glm::vec3(0.0f); }
void GameplayApi::SetRotation(entt::entity e, const glm::vec3& r) { if (Has(e)) m_Scene.Registry().get<TransformComponent>(e).Rotation = r; }
void GameplayApi::SetScale(entt::entity e, const glm::vec3& s) { if (Has(e)) m_Scene.Registry().get<TransformComponent>(e).Scale = s; }

glm::vec3 GameplayApi::Forward(entt::entity e) const {
    if (!Has(e)) return {0.0f, 0.0f, -1.0f};
    return glm::normalize(glm::vec3(m_Scene.Registry().get<TransformComponent>(e).GetRotationMatrix() * glm::vec4(0, 0, -1, 0)));
}

void GameplayApi::SetForward(entt::entity e, const glm::vec3& dir) {
    if (!Has(e) || glm::length(dir) < 1e-5f) return;
    const glm::vec3 d = glm::normalize(dir);
    // Solves Ry(yaw) * Rx(pitch) * (0,0,-1) = d, matching TransformComponent's rotation order.
    const float pitch = glm::degrees(std::asin(glm::clamp(d.y, -1.0f, 1.0f)));
    const float yaw = glm::degrees(std::atan2(-d.x, -d.z));
    m_Scene.Registry().get<TransformComponent>(e).Rotation = {pitch, yaw, 0.0f};
}

void GameplayApi::SetColor(entt::entity e, const glm::vec4& rgba) {
    if (Has(e)) m_Scene.Registry().get_or_emplace<MeshRendererComponent>(e).BaseColor = rgba;
}

void GameplayApi::SetVelocity(entt::entity e, const glm::vec3& v) {
    if (!Has(e)) return;
    if (Physics && m_Scene.Registry().all_of<RigidBodyComponent>(e)) { Physics->SetLinearVelocity(m_Scene, e, v); return; }
    m_Scene.Registry().get<TransformComponent>(e).Position += v * m_FrameDt;
}

glm::vec3 GameplayApi::Velocity(entt::entity e) const { return Physics ? Physics->GetLinearVelocity(m_Scene, e) : glm::vec3(0.0f); }
void GameplayApi::ApplyImpulse(entt::entity e, const glm::vec3& i) { if (Physics) Physics->ApplyImpulse(m_Scene, e, i); }

void GameplayApi::PlayAnimation(entt::entity e, const std::string& clip, float blendSeconds) {
    std::lock_guard lock(m_Scene.Mutex());
    auto* an = Has(e) ? m_Scene.Registry().try_get<AnimatorComponent>(e) : nullptr;
    if (!an || (an->ActiveClip == clip && an->Playing)) return;
    // The renderer turns the name into a clip index and starts the cross-fade.
    an->ActiveClip = clip;
    an->BlendDuration = std::max(0.01f, blendSeconds);
    an->Playing = true;
}

void GameplayApi::SpawnParticles(const std::string& preset, const glm::vec3& position, int count) {
    if (!Particles) return;
    auto style = ParticleEmitterComponent::Preset::Sparks;
    if (preset == "Fire") style = ParticleEmitterComponent::Preset::Fire;
    else if (preset == "Smoke") style = ParticleEmitterComponent::Preset::Smoke;
    Particles->Burst(style, position, count);
}

void GameplayApi::PlaySound(const std::string& path, const glm::vec3& position, float volume) {
    SpatialAudioEngine::Get().PlayOneShot3D(ResolveAssetPath(path), position, volume);
}

void GameplayApi::PlayBeep(float hz, float seconds, const glm::vec3& position, float volume) {
    SpatialAudioEngine::Get().PlaySynthBeep3D(hz, seconds, position, volume);
}

void GameplayApi::Log(const std::string& message) {
    if (LogSink) LogSink(message);
    else std::cout << message << "\n";
}

void GameplayApi::Reset() {
    m_Destroyed.clear();
    m_PendingScene.reset();
}

} // namespace BGE
