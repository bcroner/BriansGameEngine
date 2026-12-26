#pragma once
#include "../ECS/Scene.hpp"
#include "ScriptEngine.hpp"
#include <httplib.h>
#include <thread>
#include <atomic>

namespace BGE {

class AIBridgeServer {
public:
    AIBridgeServer(Scene& scene, ScriptEngine& scripts, int port = 8090);
    ~AIBridgeServer();

    void Start();
    void Stop();

private:
    Scene& m_Scene;
    ScriptEngine& m_Scripts;
    int m_Port;
    httplib::Server m_Server;
    std::thread m_Thread;
    std::atomic<bool> m_Running{false};
};

} // namespace BGE
