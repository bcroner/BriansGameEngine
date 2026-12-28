#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace BGE {

struct FrameProfileStats {
    float frameTimeMs = 16.6f;
    float physicsTimeMs = 0.8f;
    float scriptTimeMs = 0.4f;
    float shadowPassMs = 1.2f;
    float pbrRenderMs = 3.5f;
    float postFxMs = 0.9f;

    uint32_t drawCalls = 0;
    uint32_t triangleCount = 0;
    uint32_t activeEntities = 0;
    uint32_t activeParticles = 0;
};

class ProfilerPanel {
public:
    ProfilerPanel();

    void RecordFrame(const FrameProfileStats& stats);
    void OnImGuiRender(bool* pOpen = nullptr);

    static double GetProcessMemoryMB();

private:
    static constexpr size_t kHistorySize = 180;
    std::array<float, kHistorySize> m_FrameTimes{};
    size_t m_WriteIndex = 0;
    FrameProfileStats m_Latest{};
    float m_MasterAudioVol = 1.0f;
    bool m_PauseCapture = false;
};

} // namespace BGE
