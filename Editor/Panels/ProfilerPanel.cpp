#include "ProfilerPanel.hpp"
#include "../../Engine/Audio/SpatialAudioEngine.hpp"
#include <imgui.h>
#include <algorithm>
#include <cstdio>

#if defined(__APPLE__)
    #include <mach/mach.h>
#elif defined(__linux__)
    #include <unistd.h>
    #include <fstream>
#elif defined(_WIN32)
    #include <windows.h>
    #include <psapi.h>
#endif

namespace BGE {

ProfilerPanel::ProfilerPanel() {
    m_FrameTimes.fill(16.67f);
}

void ProfilerPanel::RecordFrame(const FrameProfileStats& stats) {
    if (m_PauseCapture) return;
    m_Latest = stats;
    m_FrameTimes[m_WriteIndex] = stats.frameTimeMs;
    m_WriteIndex = (m_WriteIndex + 1) % kHistorySize;
}

double ProfilerPanel::GetProcessMemoryMB() {
#if defined(__APPLE__)
    mach_task_basic_info_data_t info;
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS) {
        return static_cast<double>(info.resident_size) / (1024.0 * 1024.0);
    }
    return 0.0;
#elif defined(__linux__)
    std::ifstream statm("/proc/self/statm");
    long pages = 0, resident = 0;
    if (statm >> pages >> resident) {
        long pageSize = sysconf(_SC_PAGESIZE);
        return static_cast<double>(resident * pageSize) / (1024.0 * 1024.0);
    }
    return 0.0;
#elif defined(_WIN32)
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
    }
    return 0.0;
#else
    return 0.0;
#endif
}

void ProfilerPanel::OnImGuiRender(bool* pOpen) {
    if (!ImGui::Begin("Profiler & Audio Debugger", pOpen)) {
        ImGui::End();
        return;
    }

    float fps = (m_Latest.frameTimeMs > 0.001f) ? (1000.0f / m_Latest.frameTimeMs) : 0.0f;
    double rssMB = GetProcessMemoryMB();

    ImGui::Text("FPS: %.1f (%.2f ms)  |  RSS RAM: %.1f MB", fps, m_Latest.frameTimeMs, rssMB);
    ImGui::SameLine();
    ImGui::Checkbox("Pause", &m_PauseCapture);

    float maxMs = 33.3f;
    for (float v : m_FrameTimes) maxMs = std::max(maxMs, v);

    ImGui::PlotLines("##FrameHistory",
                     m_FrameTimes.data(),
                     static_cast<int>(kHistorySize),
                     static_cast<int>(m_WriteIndex),
                     "Frame Time (ms)",
                     0.0f,
                     maxMs,
                     ImVec2(-1.0f, 75.0f));

    if (ImGui::CollapsingHeader("Subsystem Pass Timings", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Columns(2, "PassCols", false);
        ImGui::Text("Jolt Physics:"); ImGui::NextColumn(); ImGui::Text("%.2f ms", m_Latest.physicsTimeMs); ImGui::NextColumn();
        ImGui::Text("C# / Lua Scripts:"); ImGui::NextColumn(); ImGui::Text("%.2f ms", m_Latest.scriptTimeMs); ImGui::NextColumn();
        ImGui::Text("Shadow Depth Pass:"); ImGui::NextColumn(); ImGui::Text("%.2f ms", m_Latest.shadowPassMs); ImGui::NextColumn();
        ImGui::Text("PBR Geometry Pass:"); ImGui::NextColumn(); ImGui::Text("%.2f ms", m_Latest.pbrRenderMs); ImGui::NextColumn();
        ImGui::Text("HDR Post-FX / Bloom:"); ImGui::NextColumn(); ImGui::Text("%.2f ms", m_Latest.postFxMs); ImGui::NextColumn();
        ImGui::Columns(1);
    }

    if (ImGui::CollapsingHeader("Scene & Render Counters", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Text("Draw Calls: %u   |   Triangles: %u", m_Latest.drawCalls, m_Latest.triangleCount);
        ImGui::Text("Active Entities: %u   |   Particles: %u", m_Latest.activeEntities, m_Latest.activeParticles);
    }

    if (ImGui::CollapsingHeader("Spatial Audio Engine (miniaudio)", ImGuiTreeNodeFlags_DefaultOpen)) {
        auto& audio = SpatialAudioEngine::Get();
        ImGui::Text("Backend Status: %s   |   Active Voices: %u",
                    audio.IsInitialized() ? "Online (48kHz 3D)" : "Standby",
                    audio.GetActiveVoiceCount());
        if (ImGui::SliderFloat("Master Volume", &m_MasterAudioVol, 0.0f, 1.5f)) {
            audio.SetMasterVolume(m_MasterAudioVol);
        }
        if (ImGui::Button("Test 3D Spatial Ping")) {
            audio.PlaySynthBeep3D(880.0f, 0.25f, glm::vec3(2.0f, 0.5f, -3.0f), 0.5f);
        }
    }

    ImGui::End();
}

} // namespace BGE
