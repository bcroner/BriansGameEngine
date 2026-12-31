#include "SpatialAudioEngine.hpp"
#include "AudioDevice.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <unordered_map>

namespace BGE {

namespace {
struct Voice {
    ma_sound Sound{};
    ma_audio_buffer Buffer{};
    std::vector<float> Samples;   // backing store for synthesised voices
    bool HasSound = false, HasBuffer = false;

    ~Voice() {
        if (HasSound) ma_sound_uninit(&Sound);
        if (HasBuffer) ma_audio_buffer_uninit(&Buffer);
    }
};
} // namespace

struct SpatialAudioEngine::EngineState {
    ma_engine Engine{};
    bool HasDevice = false;
    uint32_t NextHandle = 1;
    mutable std::mutex Mutex;
    std::unordered_map<uint32_t, std::unique_ptr<Voice>> Voices;

    void Prune() {
        std::erase_if(Voices, [](const auto& kv) { return ma_sound_at_end(&kv.second->Sound) == MA_TRUE; });
    }

    uint32_t Start(std::unique_ptr<Voice> voice, const glm::vec3& pos, float volume, float pitch) {
        ma_sound* s = &voice->Sound;
        ma_sound_set_spatialization_enabled(s, MA_TRUE);
        ma_sound_set_position(s, pos.x, pos.y, pos.z);
        ma_sound_set_min_distance(s, 1.5f);
        ma_sound_set_max_distance(s, 60.0f);
        ma_sound_set_volume(s, std::max(0.0f, volume));
        ma_sound_set_pitch(s, std::max(0.01f, pitch));
        if (ma_sound_start(s) != MA_SUCCESS) return 0;
        const uint32_t handle = NextHandle++;
        Voices.emplace(handle, std::move(voice));
        return handle;
    }
};

SpatialAudioEngine::SpatialAudioEngine() = default;
SpatialAudioEngine::~SpatialAudioEngine() { Shutdown(); }

SpatialAudioEngine& SpatialAudioEngine::Get() {
    static SpatialAudioEngine instance;
    return instance;
}

bool SpatialAudioEngine::Initialize() {
    if (m_Initialized) return true;
    auto state = std::make_unique<EngineState>();
    if (!InitAudioEngine(state->Engine, state->HasDevice)) {
        std::printf("[BGE Audio] miniaudio could not start; one-shot sounds are disabled.\n");
        return false;
    }
    if (!state->HasDevice) std::printf("[BGE Audio] No output device found; running silently.\n");
    ma_engine_set_volume(&state->Engine, m_MasterVolume);
    m_State = std::move(state);
    m_Initialized = true;
    SetListenerTransform(m_ListenerPos, m_ListenerFwd, m_ListenerUp);
    return true;
}

void SpatialAudioEngine::Shutdown() {
    if (!m_State) return;
    m_State->Voices.clear();
    ma_engine_uninit(&m_State->Engine);
    m_State.reset();
    m_Initialized = false;
}

bool SpatialAudioEngine::HasOutputDevice() const { return m_State && m_State->HasDevice; }

void SpatialAudioEngine::SetListenerTransform(const glm::vec3& position, const glm::vec3& forward,
                                              const glm::vec3& up, const glm::vec3& velocity) {
    m_ListenerPos = position;
    m_ListenerFwd = forward;
    m_ListenerUp = up;
    if (!m_State) return;
    ma_engine* e = &m_State->Engine;
    ma_engine_listener_set_position(e, 0, position.x, position.y, position.z);
    ma_engine_listener_set_direction(e, 0, forward.x, forward.y, forward.z);
    ma_engine_listener_set_world_up(e, 0, up.x, up.y, up.z);
    ma_engine_listener_set_velocity(e, 0, velocity.x, velocity.y, velocity.z);
}

uint32_t SpatialAudioEngine::PlayOneShot3D(const std::string& clipPath, const glm::vec3& position, float volume, float pitch) {
    if (!Initialize()) return 0;
    std::lock_guard lock(m_State->Mutex);
    m_State->Prune();
    auto voice = std::make_unique<Voice>();
    if (ma_sound_init_from_file(&m_State->Engine, clipPath.c_str(), MA_SOUND_FLAG_DECODE, nullptr, nullptr, &voice->Sound) != MA_SUCCESS)
        return 0;
    voice->HasSound = true;
    return m_State->Start(std::move(voice), position, volume, pitch);
}

uint32_t SpatialAudioEngine::PlaySynthBeep3D(float frequencyHz, float durationSec, const glm::vec3& position, float volume) {
    if (!Initialize()) return 0;
    std::lock_guard lock(m_State->Mutex);
    m_State->Prune();

    constexpr uint32_t kRate = 48000;
    const size_t frames = static_cast<size_t>(std::clamp(durationSec, 0.01f, 10.0f) * kRate);
    const float fade = static_cast<float>(std::min<size_t>(frames / 4 + 1, kRate / 100)); // short ramps avoid clicks
    auto voice = std::make_unique<Voice>();
    voice->Samples.resize(frames);
    for (size_t i = 0; i < frames; ++i) {
        const float env = std::min({1.0f, static_cast<float>(i) / fade, static_cast<float>(frames - i) / fade});
        voice->Samples[i] = env * std::sin(6.28318530718f * frequencyHz * static_cast<float>(i) / kRate);
    }

    ma_audio_buffer_config cfg = ma_audio_buffer_config_init(ma_format_f32, 1, frames, voice->Samples.data(), nullptr);
    cfg.sampleRate = kRate;
    if (ma_audio_buffer_init(&cfg, &voice->Buffer) != MA_SUCCESS) return 0;
    voice->HasBuffer = true;
    if (ma_sound_init_from_data_source(&m_State->Engine, &voice->Buffer, 0, nullptr, &voice->Sound) != MA_SUCCESS) return 0;
    voice->HasSound = true;
    return m_State->Start(std::move(voice), position, volume, 1.0f);
}

void SpatialAudioEngine::UpdateSourcePosition(uint32_t handle, const glm::vec3& position, const glm::vec3& velocity) {
    if (!m_State) return;
    std::lock_guard lock(m_State->Mutex);
    auto it = m_State->Voices.find(handle);
    if (it == m_State->Voices.end()) return;
    ma_sound_set_position(&it->second->Sound, position.x, position.y, position.z);
    ma_sound_set_velocity(&it->second->Sound, velocity.x, velocity.y, velocity.z);
}

void SpatialAudioEngine::StopSound(uint32_t handle) {
    if (!m_State) return;
    std::lock_guard lock(m_State->Mutex);
    m_State->Voices.erase(handle);
}

void SpatialAudioEngine::SetMasterVolume(float volume) {
    m_MasterVolume = std::clamp(volume, 0.0f, 2.0f);
    if (m_State) ma_engine_set_volume(&m_State->Engine, m_MasterVolume);
}

uint32_t SpatialAudioEngine::GetActiveVoiceCount() const {
    if (!m_State) return 0;
    std::lock_guard lock(m_State->Mutex);
    m_State->Prune();
    return static_cast<uint32_t>(m_State->Voices.size());
}

} // namespace BGE
