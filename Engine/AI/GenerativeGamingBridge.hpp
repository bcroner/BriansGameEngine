#pragma once

#include <string>
#include <queue>
#include <mutex>
#include <thread>
#include <atomic>
#include <condition_variable>
#include <cstdlib>
#include <cstdio>
#include <sstream>

namespace BriansEngine::AI {

struct GameplayNarrativeEvent {
    std::string eventType;     // "COMBAT_HIT", "AXIOM_VIOLATION", "DISCOVERY", "VICTORY"
    std::string actorRole;     // "protagonist", "antagonist", "world"
    std::string targetRole;    // optional target role
    float magnitude = 0.1f;    // [0.0f, 1.0f]
    std::string worldAxiomId;  // optional custom World Axiom ID
};

struct RemoteControllerState {
    float moveX = 0.0f;        // Phone left stick X [-1, 1]
    float moveZ = 0.0f;        // Phone left stick Y -> world Z [-1, 1]
    float aimX = 0.0f;         // Phone right stick X [-1, 1]
    float aimZ = 0.0f;         // Phone right stick Y -> world Z [-1, 1]
    bool firePressed = false;  // Phone trigger / Fire TV SELECT
    bool dashPressed = false;  // Phone B-button / Fire TV MENU
    bool strikeTriggered = false; // Fire TV D-pad / TV Receiver strike
    uint64_t seq = 0;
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
        m_inputEndpoint = "http://127.0.0";
        m_worker = std::thread(&GenerativeGamingBridge::WorkerLoop, this);
        m_inputPoller = std::thread(&GenerativeGamingBridge::InputPollLoop, this);
    }

    void Stop() {
        if (!m_running.exchange(false)) return;
        m_cv.notify_all();
        if (m_worker.joinable()) m_worker.join();
        if (m_inputPoller.joinable()) m_inputPoller.join();
    }

    void EmitEvent(const GameplayNarrativeEvent& ev) {
        {
            std::lock_guard<std::mutex> lock(m_queueMutex);
            m_eventQueue.push(ev);
        }
        m_cv.notify_one();
    }

    RemoteControllerState GetRemoteInput() const {
        std::lock_guard<std::mutex> lock(m_inputMutex);
        return m_remoteInput;
    }

    bool ConsumeFireTvStrike() {
        std::lock_guard<std::mutex> lock(m_inputMutex);
        bool triggered = m_remoteInput.strikeTriggered;
        m_remoteInput.strikeTriggered = false;
        return triggered;
    }

private:
    GenerativeGamingBridge() = default;
    ~GenerativeGamingBridge() { Stop(); }

    static float ParseJsonFloat(const std::string& json, const char* key, float defVal) {
        std::string needle = std::string("\"") + key + "\":";
        size_t pos = json.find(needle);
        if (pos == std::string::npos) return defVal;
        pos += needle.size();
        while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
        return static_cast<float>(std::atof(json.c_str() + pos));
    }

    static bool ParseJsonBool(const std::string& json, const char* key, bool defVal) {
        std::string needle = std::string("\"") + key + "\":";
        size_t pos = json.find(needle);
        if (pos == std::string::npos) return defVal;
        pos += needle.size();
        while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
        if (json.compare(pos, 4, "true") == 0) return true;
        if (json.compare(pos, 5, "false") == 0) return false;
        return defVal;
    }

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
        std::string cmd = "curl -s --max-time 1 -X POST \"" + m_endpoint + "\" "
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

    void InputPollLoop() {
        while (m_running) {
            std::string cmd = "curl -s --max-time 1 \"" + m_inputEndpoint + "\"";
            FILE* pipe = popen(cmd.c_str(), "r");
            if (pipe) {
                char buf[512];
                std::string body;
                while (fgets(buf, sizeof(buf), pipe) != nullptr) body += buf;
                int rc = pclose(pipe);
                if (rc == 0 && !body.empty() && body[0] == '{') {
                    std::lock_guard<std::mutex> lock(m_inputMutex);
                    m_remoteInput.moveX = ParseJsonFloat(body, "move_x", 0.0f);
                    m_remoteInput.moveZ = ParseJsonFloat(body, "move_y", 0.0f);
                    m_remoteInput.aimX = ParseJsonFloat(body, "aim_x", 0.0f);
                    m_remoteInput.aimZ = ParseJsonFloat(body, "aim_y", 0.0f);
                    m_remoteInput.firePressed = ParseJsonBool(body, "fire", false);
                    m_remoteInput.dashPressed = ParseJsonBool(body, "dash", false);
                    if (ParseJsonBool(body, "strike", false) || body.find("\"STRIKE\"") != std::string::npos) {
                        m_remoteInput.strikeTriggered = true;
                    }
                    m_remoteInput.seq++;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(33)); // ~30Hz LAN controller poll
        }
    }

    std::string m_endpoint;
    std::string m_inputEndpoint;
    std::atomic<bool> m_running{false};
    std::thread m_worker;
    std::thread m_inputPoller;
    std::mutex m_queueMutex;
    std::condition_variable m_cv;
    std::queue<GameplayNarrativeEvent> m_eventQueue;
    mutable std::mutex m_inputMutex;
    RemoteControllerState m_remoteInput{};
};

} // namespace BriansEngine::AI
