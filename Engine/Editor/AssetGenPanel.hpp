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
    }

    // Callback invoked on the main thread once a .glb finishes generating
    std::function<void(const std::string& glbPath, bool autoRigged)> OnAssetReady;

    void OnImGuiRender() {
        ImGui::Begin("AI 3D Asset Generator");

        if (ImGui::Button("Ping bag-server")) {
            m_ServerOnline = m_Bridge.IsServerHealthy();
        }
        ImGui::SameLine();
        ImGui::TextColored(
            m_ServerOnline ? ImVec4(0.2f, 0.9f, 0.3f, 1.0f) : ImVec4(0.9f, 0.3f, 0.2f, 1.0f),
            m_ServerOnline ? "Connected (127.0.0.1:8420)" : "Offline (start 'bag-server')"
        );

        ImGui::Separator();
        ImGui::InputText("Prompt", m_PromptBuf, sizeof(m_PromptBuf));
        ImGui::InputText("Output GLB", m_OutBuf, sizeof(m_OutBuf));

        const char* models[] = { "triposr", "instantmesh", "trellis", "offline" };
        ImGui::Combo("3D Model", &m_ModelIdx, models, IM_ARRAYSIZE(models));
        ImGui::Checkbox("Auto-Rig Humanoid Skeleton", &m_AutoRig);

        bool isGenerating = m_PendingJob.valid();
        if (isGenerating) {
            ImGui::BeginDisabled();
        }
        if (ImGui::Button("Generate & Spawn 3D Asset")) {
            AssetGenRequest req;
            req.prompt = m_PromptBuf;
            req.outputPath = std::filesystem::absolute(m_OutBuf).string();
            req.model = models[m_ModelIdx];
            req.autoRig = m_AutoRig;
            m_StatusText = "Generating 3D mesh on bag-server...";
            m_PendingJob = m_Bridge.GenerateAsync(req);
        }
        if (isGenerating) {
            ImGui::EndDisabled();
        }

        // Poll async future without blocking frame rendering
        if (m_PendingJob.valid() &&
            m_PendingJob.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
            AssetGenResult res = m_PendingJob.get();
            if (res.success) {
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
    bool m_AutoRig = false;
    std::string m_StatusText = "Idle";
    std::future<AssetGenResult> m_PendingJob;
};

} // namespace BGE
