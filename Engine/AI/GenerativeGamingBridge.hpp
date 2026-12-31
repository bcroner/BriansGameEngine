#pragma once

#include "../Net/LocalHttp.hpp"
#include <nlohmann/json.hpp>
#include <chrono>
#include <cstdint>

#include <string>
#include <queue>
#include <mutex>
#include <thread>
#include <atomic>
#include <condition_variable>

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

    // Events go to GenerativeGaming (POST :8081/gaming/event). It forwards the phone gamepad to
    // GenerativeCinema, which is where controller input is read from (GET :8080/gcc/input).
    void Start(const std::string& host = "127.0.0.1", int gamingPort = 8081, int cinemaPort = 8080) {
        if (m_running.exchange(true)) return;
        m_host = host;
        m_gamingPort = gamingPort;
        m_cinemaPort = cinemaPort;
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
            if (m_eventQueue.size() >= 256) m_eventQueue.pop(); // nobody listening; keep the newest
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

    static std::string SerializeJson(const GameplayNarrativeEvent& ev) {
        return nlohmann::json{{"event_type", ev.eventType}, {"actor_role", ev.actorRole}, {"target_role", ev.targetRole},
                              {"magnitude", ev.magnitude}, {"world_axiom_id", ev.worldAxiomId}}
            .dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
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
            BGE::Net::Post(m_host, m_gamingPort, "/gaming/event", SerializeJson(nextEvent), "application/json", 1000);
        }
    }

    void InputPollLoop() {
        while (m_running) {
            const auto res = BGE::Net::Get(m_host, m_cinemaPort, "/gcc/input", 500);
            const auto body = res.Ok() ? nlohmann::json::parse(res.Body, nullptr, false) : nlohmann::json();
            const bool online = body.is_object();
            {
                std::lock_guard<std::mutex> lock(m_inputMutex);
                if (!online) {
                    m_remoteInput = {};
                } else {
                    auto number = [&](const char* k) { return body.contains(k) && body[k].is_number() ? body[k].get<float>() : 0.0f; };
                    const std::string action = body.contains("action") && body["action"].is_string() ? body["action"].get<std::string>() : "NONE";
                    const auto seq = static_cast<uint64_t>(number("seq"));
                    m_remoteInput.moveX = number("move_x");
                    m_remoteInput.moveZ = number("move_z");
                    m_remoteInput.firePressed = action == "FIRE" || action == "STRIKE";
                    m_remoteInput.dashPressed = action == "DASH";
                    // A strike is a single press: count it once per message, and not on first contact.
                    if (action == "STRIKE" && m_remoteInput.seq != 0 && seq != m_remoteInput.seq) m_remoteInput.strikeTriggered = true;
                    m_remoteInput.seq = seq;
                }
            }
            // About 30 Hz while connected; once a second while waiting for the server.
            for (int waited = 0; waited < (online ? 33 : 1000) && m_running; waited += 33)
                std::this_thread::sleep_for(std::chrono::milliseconds(33));
        }
    }

    std::string m_host = "127.0.0.1";
    int m_gamingPort = 8081;
    int m_cinemaPort = 8080;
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
