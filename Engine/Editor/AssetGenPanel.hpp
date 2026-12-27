#pragma once
#include "../AI/AssetGeneratorBridge.hpp"
#include <imgui.h>
#include <future>
#include <string>
#include <cstring>
#include <filesystem>

namespace BGE {

class AssetGenPanel {
public:
    AssetGenPanel() : m_Bridge("127.0.0.1", 8420) {
        std::strncpy(m_PromptBuf, "cyberpunk robotic drone", sizeof(m_PromptBuf));
        std::strncpy(m_OutBuf, "Sandbox/GeneratedAssets/drone.glb", sizeof(m_OutBuf));
        m_BootFuture = std::async(std::launch::async, [this]() {
            return m_Bridge.EnsureServerRunning();
        });
    }

    std::function<void(const std::string& glbPath, bool autoRigged)> OnAssetReady;

    void OnImGuiRender() {
        if (m_BootFuture.valid() &&
            m_BootFuture.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
            m_ServerOnline = m_BootFuture.get();
            m_StatusText = m_ServerOnline ? "bag-server auto-started & ready" : "bag-server offline";
        }

        ImGui::Begin("AI 3D Asset Generator");

        if (ImGui::Button(m_ServerOnline ? "Ping bag-server" : "Start bag-server")) {
            m_StatusText = "Starting bag-server...";
            m_BootFuture = std::async(std::launch::async, [this]() {
                return m_Bridge.EnsureServerRunning();
            });
        }
        ImGui::SameLine();
        ImGui::TextColored(
            m_ServerOnline ? ImVec4(0.2f, 0.9f, 0.3f, 1.0f) : ImVec4(0.95f, 0.65f, 0.15f, 1.0f),
            m_ServerOnline ? "Connected (127.0.0.1:8420)" : "Starting / Offline"
        );

        ImGui::Separator();
        ImGui::InputText("Prompt", m_PromptBuf, sizeof(m_PromptBuf));
        ImGui::InputText("Output GLB", m_OutBuf, sizeof(m_OutBuf));

        const char* models[] = { "triposr", "instantmesh", "trellis", "offline" };
        ImGui::Combo("3D Model", &m_ModelIdx, models, IM_ARRAYSIZE(models));
        ImGui::Checkbox("Auto-Rig + Walk/Idle Keyframes", &m_AutoRig);
        const char* rigs[] = { "humanoid", "quadruped", "prop" };
        if (m_AutoRig) ImGui::Combo("Rig Preset", &m_RigIdx, rigs, IM_ARRAYSIZE(rigs));

        bool isGenerating = m_PendingJob.valid();
        if (isGenerating) ImGui::BeginDisabled();
        if (ImGui::Button("Generate & Spawn 3D Asset")) {
            AssetGenRequest req;
            req.prompt = m_PromptBuf;
            req.outputPath = std::filesystem::absolute(m_OutBuf).string();
            req.model = models[m_ModelIdx];
            req.autoRig = m_AutoRig;
            req.rigType = rigs[m_RigIdx];
            m_StatusText = "Generating 3D mesh on bag-server...";
            m_PendingJob = m_Bridge.GenerateAsync(req);
        }
        if (isGenerating) ImGui::EndDisabled();

        if (m_PendingJob.valid() &&
            m_PendingJob.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
            AssetGenResult res = m_PendingJob.get();
            if (res.success) {
                m_ServerOnline = true;
                m_StatusText = "Spawned: " + res.glbPath;
                if (OnAssetReady) {
                    OnAssetReady(res.glbPath, res.autoRigged);
                }
            } else {
                m_StatusText = "Error: " + res.errorMessage;
            }
        }

        ImGui::TextWrapped("%s", m_StatusText.c_str());
        ImGui::End();
    }

private:
    AssetGeneratorBridge m_Bridge;
    bool m_ServerOnline = false;
    char m_PromptBuf[256]{};
    char m_OutBuf[256]{};
    int m_ModelIdx = 0;
    bool m_AutoRig = true;
    int m_RigIdx = 0;
    std::string m_StatusText = "Auto-launching bag-server...";
    std::future<bool> m_BootFuture;
    std::future<AssetGenResult> m_PendingJob;
};

} // namespace BGE
