#pragma once

#include <imgui.h>
#include <string>
#include <thread>
#include <atomic>
#include <mutex>
#include <chrono>
#include <cstdlib>
#include "Net/LanAddress.hpp"
#include "Net/LocalHttp.hpp"
#include "AI/GenerativeGamingBridge.hpp"

namespace BriansEngine::Editor {

class GenerativeGamingPanel {
public:
    GenerativeGamingPanel() {
        m_lanIp = BGE::Net::DetectLanAddress();
        m_controllerUrl = "http://" + m_lanIp + ":8081/controller";
        m_tvUrl = "http://" + m_lanIp + ":8081/tv";
        m_running = true;
        m_poller = std::thread(&GenerativeGamingPanel::PollLoop, this);
    }

    ~GenerativeGamingPanel() {
        m_running = false;
        if (m_poller.joinable()) m_poller.join();
    }

    void OnImGuiRender() {
        if (!ImGui::Begin("GenerativeGaming Telemetry")) {
            ImGui::End();
            return;
        }

        int act = 1;
        float tension = 0.25f;
        float stability = 0.85f;
        float lambda = 0.35f;
        float protagHp = 100.0f;
        float antagHp = 100.0f;
        bool connected = false;

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            act = m_act;
            tension = m_tension;
            stability = m_stability;
            lambda = m_lambda;
            protagHp = m_protagHp;
            antagHp = m_antagHp;
            connected = m_connected;
        }

        ImGui::Text("Bridge Status:");
        ImGui::SameLine();
        if (connected) {
            ImGui::TextColored(ImVec4(0.2f, 0.9f, 0.3f, 1.0f), "ONLINE (:8081)");
        } else {
            ImGui::TextColored(ImVec4(0.9f, 0.3f, 0.2f, 1.0f), "OFFLINE (:8081)");
        }

        ImGui::Separator();
        ImGui::Text("LAN Streaming & Virtual Controller:");
        ImGui::Text("Phone Gamepad:");
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.35f, 0.75f, 1.0f, 1.0f), "%s", m_controllerUrl.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Copy Pad URL")) {
            ImGui::SetClipboardText(m_controllerUrl.c_str());
        }

        ImGui::Text("TV Receiver:  ");
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(0.35f, 0.75f, 1.0f, 1.0f), "%s", m_tvUrl.c_str());
        ImGui::SameLine();
        if (ImGui::SmallButton("Copy TV URL")) {
            ImGui::SetClipboardText(m_tvUrl.c_str());
        }

        ImGui::Separator();
        ImGui::Text("Current Narrative Act: ACT %d", act);

        ImGui::ProgressBar(tension, ImVec2(-1.0f, 0.0f), ("Tension: " + std::to_string(int(tension * 100)) + "%").c_str());
        ImGui::ProgressBar(stability, ImVec2(-1.0f, 0.0f), ("Big Arc Stability: " + std::to_string(int(stability * 100)) + "%").c_str());
        ImGui::ProgressBar(lambda, ImVec2(-1.0f, 0.0f), ("Lambda (Chaos): " + std::to_string(int(lambda * 100)) + "%").c_str());

        ImGui::Separator();
        ImGui::Text("Protagonist HP: %.1f | Antagonist HP: %.1f", protagHp, antagHp);

        ImGui::Separator();
        ImGui::Text("Manual Event Triggers:");
        if (ImGui::Button("Combat Hit (+Tension)")) {
            BriansEngine::AI::GenerativeGamingBridge::Get().EmitEvent({
                .eventType = "COMBAT_HIT",
                .actorRole = "protagonist",
                .targetRole = "antagonist",
                .magnitude = 0.25f
            });
        }
        ImGui::SameLine();
        if (ImGui::Button("Axiom Violation (+Lambda)")) {
            BriansEngine::AI::GenerativeGamingBridge::Get().EmitEvent({
                .eventType = "AXIOM_VIOLATION",
                .actorRole = "antagonist",
                .targetRole = "world",
                .magnitude = 0.50f,
                .worldAxiomId = "AXIOM_MANUAL_OVERRIDE"
            });
        }
        ImGui::SameLine();
        if (ImGui::Button("Discovery (-Tension)")) {
            BriansEngine::AI::GenerativeGamingBridge::Get().EmitEvent({
                .eventType = "DISCOVERY",
                .actorRole = "protagonist",
                .targetRole = "world",
                .magnitude = 0.20f
            });
        }

        ImGui::End();
    }

private:
    static float ExtractJsonFloat(const std::string& json, const std::string& key, float fallback) {
        size_t pos = json.find("\"" + key + "\":");
        if (pos == std::string::npos) return fallback;
        pos += key.length() + 3;
        return static_cast<float>(std::atof(json.c_str() + pos));
    }

    void PollLoop() {
        while (m_running) {
            const auto res = BGE::Net::Get("127.0.0.1", 8081, "/gaming/state", 1000);
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_connected = res.Ok() && res.Body.find("\"act\"") != std::string::npos;
                if (m_connected) {
                    m_act = static_cast<int>(ExtractJsonFloat(res.Body, "act", 1.0f));
                    m_tension = ExtractJsonFloat(res.Body, "tension", 0.25f);
                    m_stability = ExtractJsonFloat(res.Body, "big_arc_stability", 0.85f);
                    m_lambda = ExtractJsonFloat(res.Body, "lambda", 0.35f);
                    m_protagHp = ExtractJsonFloat(res.Body, "protagonist_hp", 100.0f);
                    m_antagHp = ExtractJsonFloat(res.Body, "antagonist_hp", 100.0f);
                }
            }
            for (int i = 0; i < 10 && m_running; ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
    }

    std::string m_lanIp;
    std::string m_controllerUrl;
    std::string m_tvUrl;
    std::atomic<bool> m_running{false};
    std::thread m_poller;
    std::mutex m_mutex;
    bool m_connected = false;
    int m_act = 1;
    float m_tension = 0.25f;
    float m_stability = 0.85f;
    float m_lambda = 0.35f;
    float m_protagHp = 100.0f;
    float m_antagHp = 100.0f;
};

} // namespace BriansEngine::Editor
