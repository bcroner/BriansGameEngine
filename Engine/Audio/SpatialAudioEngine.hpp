#pragma once
#include <glm/glm.hpp>
#include <string>
#include <vector>
#include <cstdint>
#include <memory>

namespace BGE {

class SpatialAudioEngine {
public:
    static SpatialAudioEngine& Get();

    bool Initialize();
    void Shutdown();

    void SetListenerTransform(const glm::vec3& position,
                              const glm::vec3& forward,
                              const glm::vec3& up,
                              const glm::vec3& velocity = glm::vec3(0.0f));

    uint32_t PlayOneShot3D(const std::string& clipPath,
                           const glm::vec3& position,
                           float volume = 1.0f,
                           float pitch = 1.0f);

    uint32_t PlaySynthBeep3D(float frequencyHz,
                             float durationSec,
                             const glm::vec3& position,
                             float volume = 0.35f);

    void UpdateSourcePosition(uint32_t handle, const glm::vec3& position, const glm::vec3& velocity = glm::vec3(0.0f));
    void StopSound(uint32_t handle);
    void SetMasterVolume(float volume);
    float GetMasterVolume() const { return m_MasterVolume; }
    uint32_t GetActiveVoiceCount() const;
    bool IsInitialized() const { return m_Initialized; }
    // False when no output device was found and the engine is running silently.
    bool HasOutputDevice() const;

private:
    SpatialAudioEngine();
    ~SpatialAudioEngine();

    bool m_Initialized = false;
    float m_MasterVolume = 1.0f;
    glm::vec3 m_ListenerPos{0.0f};
    glm::vec3 m_ListenerFwd{0.0f, 0.0f, -1.0f};
    glm::vec3 m_ListenerUp{0.0f, 1.0f, 0.0f};
    struct EngineState;
    std::unique_ptr<EngineState> m_State;
};

} // namespace BGE
