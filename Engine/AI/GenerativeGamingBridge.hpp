#pragma once

#include <string>
#include <queue>
#include <mutex>
#include <thread>
#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <sstream>

namespace BriansEngine::AI {

struct GameplayNarrativeEvent {
    std::string eventType;     // "COMBAT_HIT", "AXIOM_VIOLATION", "DISCOVERY", "VICTORY"
    std::string actorRole;     // "protagonist", "antagonist", "world"
    std::string targetRole;    // optional target role
    float magnitude = 0.1f;    // [0.0f, 1.0f]
    std::string worldAxiomId;  // optional custom World Axiom ID
};

class GenerativeGamingBridge {
public:
    static GenerativeGamingBridge& Get() {
        static GenerativeGamingBridge instance;
        return instance;
    }

    void Start(const std::string& bridgeUrl = "http://127.0.0") {
        if (m_running.exchange(true)) return;
        m_endpoint = bridgeUrl;
        m_worker = std::thread(&GenerativeGamingBridge::WorkerLoop, this);
    }

    void Stop() {
        if (!m_running.exchange(false)) return;
        m_cv.notify_all();
        if (m_worker.joinable()) {
            m_worker.join();
        }
    }

    void EmitEvent(const GameplayNarrativeEvent& ev) {
        {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            m_eventQueue.push(ev);
        }
        m_cv.notify_one();
    }

private:
    GenerativeGamingBridge() = default;
    ~GenerativeGamingBridge() { Stop(); }

    std::string SerializeJson(const GameplayNarrativeEvent& ev) const {
        std::ostringstream oss;
        oss << "{"
            << "\"event_type\":\"" << ev.eventType << "\","
            << "\"actor_role\":\"" << ev.actorRole << "\","
            << "\"target_role\":\"" << ev.targetRole << "\","
            << "\"magnitude\":" << ev.magnitude << ","
            << "\"world_axiom_id\":\"" << ev.worldAxiomId << "\""
            << "}";
        return oss.str();
    }

    void PostHttpJson(const std::string& jsonPayload) const {
        std::string cmd = "curl -s -X POST \"" + m_endpoint + "\" "
                          "-H \"Content-Type: application/json\" "
                          "-d '" + jsonPayload + "' > /dev/null 2>&1";
        std::system(cmd.c_str());
    }

    void WorkerLoop() {
        while (m_running) {
            GameplayNarrativeEvent nextEvent;
            {
                std::unique_lock<std::mutex> lock(m_queueMutex);
                m_cv.wait(lock, [this] { return !m_eventQueue.empty() || !m_running; });
                if (!m_running && m_eventQueue.empty()) break;
                nextEvent = std::move(m_eventQueue.front());
                m_eventQueue.pop();
            }
            PostHttpJson(SerializeJson(nextEvent));
        }
    }

    std::string m_endpoint;
    std::atomic<bool> m_running{false};
    std::thread m_worker;
    std::mutex m_queueMutex;
    std::condition_variable m_cv;
    std::queue<GameplayNarrativeEvent> m_eventQueue;
};

} // namespace BriansEngine::AI
