#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>
#include "AudioEngine.hpp"
#include "../ECS/Components.hpp"
#include <unordered_map>
#include <filesystem>

namespace fs = std::filesystem;

namespace BGE {

struct AudioEngine::Impl {
    ma_engine engine;
    bool initialized = false;
    std::unordered_map<uint32_t, std::unique_ptr<ma_sound>> sounds;
};

AudioEngine::AudioEngine() : m_Impl(std::make_unique<Impl>()) {
    if (ma_engine_init(nullptr, &m_Impl->engine) == MA_SUCCESS) {
        m_Impl->initialized = true;
    }
}

AudioEngine::~AudioEngine() {
    m_Impl->sounds.clear();
    if (m_Impl->initialized) ma_engine_uninit(&m_Impl->engine);
}

void AudioEngine::OnPlayStart(Scene& scene) {
    if (!m_Impl->initialized) return;
    std::lock_guard<std::mutex> lock(scene.Mutex());
    auto view = scene.Registry().view<TransformComponent, AudioSourceComponent>();
    for (auto e : view) {
        auto& ac = view.get<AudioSourceComponent>(e);
        const auto& tc = view.get<TransformComponent>(e);
        if (!ac.PlayOnStart || ac.AudioPath.empty() || !fs::exists(ac.AudioPath)) continue;

        auto snd = std::make_unique<ma_sound>();
        if (ma_sound_init_from_file(&m_Impl->engine, ac.AudioPath.c_str(), 0, nullptr, nullptr, snd.get()) == MA_SUCCESS) {
            ma_sound_set_volume(snd.get(), ac.Volume);
            ma_sound_set_looping(snd.get(), ac.Loop ? MA_TRUE : MA_FALSE);
            ma_sound_set_spatialization_enabled(snd.get(), ac.Spatialize3D ? MA_TRUE : MA_FALSE);
            ma_sound_set_min_distance(snd.get(), ac.MinDistance);
            ma_sound_set_max_distance(snd.get(), ac.MaxDistance);
            ma_sound_set_position(snd.get(), tc.Position.x, tc.Position.y, tc.Position.z);
            ma_sound_start(snd.get());
            ac.IsPlaying = true;
            m_Impl->sounds[static_cast<uint32_t>(e)] = std::move(snd);
        }
    }
}

void AudioEngine::Update(Scene& scene, const glm::vec3& listenerPos, const glm::vec3& listenerForward) {
    if (!m_Impl->initialized) return;
    ma_engine_listener_set_position(&m_Impl->engine, 0, listenerPos.x, listenerPos.y, listenerPos.z);
    ma_engine_listener_set_direction(&m_Impl->engine, 0, listenerForward.x, listenerForward.y, listenerForward.z);

    std::lock_guard<std::mutex> lock(scene.Mutex());
    auto view = scene.Registry().view<TransformComponent, AudioSourceComponent>();
    for (auto e : view) {
        uint32_t key = static_cast<uint32_t>(e);
        auto it = m_Impl->sounds.find(key);
        if (it == m_Impl->sounds.end()) continue;
        const auto& tc = view.get<TransformComponent>(e);
        const auto& ac = view.get<AudioSourceComponent>(e);
        ma_sound_set_position(it->second.get(), tc.Position.x, tc.Position.y, tc.Position.z);
        ma_sound_set_volume(it->second.get(), ac.Volume);
    }
}

void AudioEngine::OnPlayStop(Scene& scene) {
    for (auto& [k, snd] : m_Impl->sounds) {
        ma_sound_stop(snd.get());
        ma_sound_uninit(snd.get());
    }
    m_Impl->sounds.clear();
    std::lock_guard<std::mutex> lock(scene.Mutex());
    for (auto e : scene.Registry().view<AudioSourceComponent>()) {
        scene.Registry().get<AudioSourceComponent>(e).IsPlaying = false;
    }
}

} // namespace BGE
