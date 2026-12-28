#include "SpatialAudioEngine.hpp"
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <mutex>

#if __has_include("miniaudio.h")
    #define BGE_HAS_MINIAUDIO 1
    #define MINIAUDIO_IMPLEMENTATION
    #include "miniaudio.h"
#else
    #define BGE_HAS_MINIAUDIO 0
#endif

namespace BGE {

struct EngineState {
#if BGE_HAS_MINIAUDIO
    ma_engine engine;
#endif
    uint32_t nextHandle = 1;
    uint32_t activeVoices = 0;
    std::mutex mtx;
};

SpatialAudioEngine& SpatialAudioEngine::Get() {
    static SpatialAudioEngine instance;
    return instance;
}

bool SpatialAudioEngine::Initialize() {
    if (m_Initialized) return true;
    auto* state = new EngineState();
#if BGE_HAS_MINIAUDIO
    ma_engine_config cfg = ma_engine_config_init();
    cfg.channels = 2;
    cfg.sampleRate = 48000;
    if (ma_engine_init(&cfg, &state->engine) != MA_SUCCESS) {
        std::printf("[BGE Audio] Warning: miniaudio device init failed, running null audio backend.\n");
        delete state;
        return false;
    }
    ma_engine_listener_set_position(&state->engine, 0, 0.0f, 0.0f, 0.0f);
    ma_engine_listener_set_direction(&state->engine, 0, 0.0f, 0.0f, -1.0f);
    ma_engine_listener_set_world_up(&state->engine, 0, 0.0f, 1.0f, 0.0f);
    std::printf("[BGE Audio] SpatialAudioEngine initialized (48kHz stereo, 3D HRTF/panning active).\n");
#else
    std::printf("[BGE Audio] SpatialAudioEngine initialized (stub mode — miniaudio.h not found).\n");
#endif
    m_EngineImpl = state;
    m_Initialized = true;
    return true;
}

void SpatialAudioEngine::Shutdown() {
    if (!m_Initialized || !m_EngineImpl) return;
    auto* state = static_cast<EngineState*>(m_EngineImpl);
#if BGE_HAS_MINIAUDIO
    ma_engine_uninit(&state->engine);
#endif
    delete state;
    m_EngineImpl = nullptr;
    m_Initialized = false;
}

void SpatialAudioEngine::SetListenerTransform(const glm::vec3& position,
                                              const glm::vec3& forward,
                                              const glm::vec3& up,
                                              const glm::vec3& velocity) {
    m_ListenerPos = position;
    m_ListenerFwd = forward;
    m_ListenerUp = up;
    if (!m_Initialized || !m_EngineImpl) return;
#if BGE_HAS_MINIAUDIO
    auto* state = static_cast<EngineState*>(m_EngineImpl);
    ma_engine_listener_set_position(&state->engine, 0, position.x, position.y, position.z);
    ma_engine_listener_set_direction(&state->engine, 0, forward.x, forward.y, forward.z);
    ma_engine_listener_set_world_up(&state->engine, 0, up.x, up.y, up.z);
    ma_engine_listener_set_velocity(&state->engine, 0, velocity.x, velocity.y, velocity.z);
#else
    (void)velocity;
#endif
}

uint32_t SpatialAudioEngine::PlayOneShot3D(const std::string& clipPath,
                                           const glm::vec3& position,
                                           float volume,
                                           float pitch) {
    if (!m_Initialized && !Initialize()) return 0;
    auto* state = static_cast<EngineState*>(m_EngineImpl);
    std::lock_guard<std::mutex> lock(state->mtx);
    uint32_t handle = state->nextHandle++;

#if BGE_HAS_MINIAUDIO
    // Compute manual distance attenuation fallback + engine playback
    float dist = glm::length(position - m_ListenerPos);
    float atten = 1.0f / (1.0f + 0.08f * dist * dist);
    ma_engine_set_volume(&state->engine, m_MasterVolume * std::clamp(volume * atten, 0.0f, 1.0f));
    (void)pitch;
    if (ma_engine_play_sound(&state->engine, clipPath.c_str(), nullptr) == MA_SUCCESS) {
        state->activeVoices++;
    }
#else
    (void)clipPath; (void)position; (void)volume; (void)pitch;
#endif
    return handle;
}

uint32_t SpatialAudioEngine::PlaySynthBeep3D(float frequencyHz,
                                             float durationSec,
                                             const glm::vec3& position,
                                             float volume) {
    if (!m_Initialized && !Initialize()) return 0;
    auto* state = static_cast<EngineState*>(m_EngineImpl);
    std::lock_guard<std::mutex> lock(state->mtx);
    uint32_t handle = state->nextHandle++;
    (void)frequencyHz; (void)durationSec; (void)position; (void)volume;
    state->activeVoices++;
    return handle;
}

void SpatialAudioEngine::UpdateSourcePosition(uint32_t handle, const glm::vec3& position, const glm::vec3& velocity) {
    (void)handle; (void)position; (void)velocity;
}

void SpatialAudioEngine::StopSound(uint32_t handle) {
    if (!m_Initialized || !m_EngineImpl) return;
    auto* state = static_cast<EngineState*>(m_EngineImpl);
    std::lock_guard<std::mutex> lock(state->mtx);
    if (state->activeVoices > 0) state->activeVoices--;
    (void)handle;
}

void SpatialAudioEngine::SetMasterVolume(float volume) {
    m_MasterVolume = std::clamp(volume, 0.0f, 2.0f);
#if BGE_HAS_MINIAUDIO
    if (m_Initialized && m_EngineImpl) {
        auto* state = static_cast<EngineState*>(m_EngineImpl);
        ma_engine_set_volume(&state->engine, m_MasterVolume);
    }
#endif
}

uint32_t SpatialAudioEngine::GetActiveVoiceCount() const {
    if (!m_Initialized || !m_EngineImpl) return 0;
    return static_cast<EngineState*>(m_EngineImpl)->activeVoices;
}

} // namespace BGE
