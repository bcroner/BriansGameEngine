#include "AudioEngine.hpp"
#include "AudioDevice.hpp"
#include "../ECS/Components.hpp"
#include <filesystem>
#include <unordered_map>

namespace fs = std::filesystem;

namespace BGE {

struct AudioEngine::Impl {
    ma_engine engine{};
    bool initialized = false;
    bool hasDevice = false;
    bool playing = false;
    std::unordered_map<entt::entity, std::unique_ptr<ma_sound>> sounds;

    void StopAll() {
        for (auto& [e, snd] : sounds) ma_sound_uninit(snd.get());
        sounds.clear();
    }

    void StartSource(entt::entity e, const TransformComponent& tc, AudioSourceComponent& ac) {
        if (ac.AudioPath.empty() || !fs::exists(ac.AudioPath)) return;
        auto snd = std::make_unique<ma_sound>();
        if (ma_sound_init_from_file(&engine, ac.AudioPath.c_str(), 0, nullptr, nullptr, snd.get()) != MA_SUCCESS) return;
        ma_sound_set_volume(snd.get(), ac.Volume);
        ma_sound_set_looping(snd.get(), ac.Loop ? MA_TRUE : MA_FALSE);
        ma_sound_set_spatialization_enabled(snd.get(), ac.Spatialize3D ? MA_TRUE : MA_FALSE);
        ma_sound_set_min_distance(snd.get(), ac.MinDistance);
        ma_sound_set_max_distance(snd.get(), ac.MaxDistance);
        ma_sound_set_position(snd.get(), tc.Position.x, tc.Position.y, tc.Position.z);
        ma_sound_start(snd.get());
        ac.IsPlaying = true;
        sounds[e] = std::move(snd);
    }
};

AudioEngine::AudioEngine() : m_Impl(std::make_unique<Impl>()) {
    m_Impl->initialized = InitAudioEngine(m_Impl->engine, m_Impl->hasDevice);
}

AudioEngine::~AudioEngine() {
    m_Impl->StopAll();
    if (m_Impl->initialized) ma_engine_uninit(&m_Impl->engine);
}

void AudioEngine::OnPlayStart(Scene& scene) {
    if (!m_Impl->initialized) return;
    std::lock_guard lock(scene.Mutex());
    m_Impl->StopAll();
    m_Impl->playing = true;
    for (auto e : scene.Registry().view<AudioSourceComponent>()) scene.Registry().get<AudioSourceComponent>(e).IsPlaying = false;
}

void AudioEngine::Update(Scene& scene, const glm::vec3& listenerPos, const glm::vec3& listenerForward) {
    if (!m_Impl->initialized || !m_Impl->playing) return;
    ma_engine_listener_set_position(&m_Impl->engine, 0, listenerPos.x, listenerPos.y, listenerPos.z);
    ma_engine_listener_set_direction(&m_Impl->engine, 0, listenerForward.x, listenerForward.y, listenerForward.z);

    std::lock_guard lock(scene.Mutex());
    auto& reg = scene.Registry();
    std::erase_if(m_Impl->sounds, [&](auto& kv) {
        if (reg.valid(kv.first) && reg.all_of<AudioSourceComponent>(kv.first)) return false;
        ma_sound_uninit(kv.second.get());
        return true;
    });

    auto view = reg.view<TransformComponent, AudioSourceComponent>();
    for (auto e : view) {
        const auto& tc = view.get<TransformComponent>(e);
        auto& ac = view.get<AudioSourceComponent>(e);
        auto it = m_Impl->sounds.find(e);
        if (it == m_Impl->sounds.end()) {
            // Covers sources present at Play and ones spawned while the game is running.
            if (ac.PlayOnStart && !ac.IsPlaying) m_Impl->StartSource(e, tc, ac);
            continue;
        }
        ma_sound_set_position(it->second.get(), tc.Position.x, tc.Position.y, tc.Position.z);
        ma_sound_set_volume(it->second.get(), ac.Volume);
    }
}

void AudioEngine::OnPlayStop(Scene& scene) {
    m_Impl->StopAll();
    m_Impl->playing = false;
    std::lock_guard lock(scene.Mutex());
    for (auto e : scene.Registry().view<AudioSourceComponent>()) scene.Registry().get<AudioSourceComponent>(e).IsPlaying = false;
}

} // namespace BGE
