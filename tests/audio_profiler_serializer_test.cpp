#include "../Engine/Audio/SpatialAudioEngine.hpp"
#include "../Editor/Panels/ProfilerPanel.hpp"
#include "../Engine/Serialization/SceneSerializer.hpp"
#include "../Engine/ECS/Scene.hpp"
#include "../Engine/ECS/Components.hpp"

#include <cassert>
#include <cstdio>
#include <cmath>
#include <filesystem>

using namespace BGE;

static void TestSpatialAudioEngine() {
    auto& audio = SpatialAudioEngine::Get();
    // Initialize (succeeds on hardware audio devices, gracefully falls back on headless CI)
    bool initOk = audio.Initialize();
    (void)initOk;

    audio.SetMasterVolume(1.25f);
    assert(std::fabs(audio.GetMasterVolume() - 1.25f) < 1e-4f);

    // Clamping upper bound (2.0f) and lower bound (0.0f)
    audio.SetMasterVolume(5.0f);
    assert(std::fabs(audio.GetMasterVolume() - 2.0f) < 1e-4f);
    audio.SetMasterVolume(-1.0f);
    assert(std::fabs(audio.GetMasterVolume() - 0.0f) < 1e-4f);
    audio.SetMasterVolume(1.0f);

    audio.SetListenerTransform(
        glm::vec3(1.0f, 2.0f, 3.0f),
        glm::vec3(0.0f, 0.0f, -1.0f),
        glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(0.5f, 0.0f, 0.0f)
    );

    if (audio.IsInitialized()) {
        uint32_t h1 = audio.PlaySynthBeep3D(440.0f, 0.1f, glm::vec3(2.0f, 2.0f, 1.0f), 0.3f);
        assert(h1 > 0);
        uint32_t voices = audio.GetActiveVoiceCount();
        assert(voices >= 1);
        audio.UpdateSourcePosition(h1, glm::vec3(3.0f, 2.0f, 0.0f));
        audio.StopSound(h1);
        assert(audio.GetActiveVoiceCount() == voices - 1);
    }

    audio.Shutdown();
    assert(!audio.IsInitialized());
    std::printf("[PASS] TestSpatialAudioEngine\n");
}

static void TestProfilerPanel() {
    ProfilerPanel profiler;

    for (int i = 0; i < 200; ++i) {
        FrameProfileStats stats{};
        stats.frameTimeMs = 16.0f + static_cast<float>(i % 5) * 0.25f;
        stats.physicsTimeMs = 1.1f;
        stats.scriptTimeMs = 0.5f;
        stats.shadowPassMs = 1.4f;
        stats.pbrRenderMs = 4.2f;
        stats.postFxMs = 0.8f;
        stats.drawCalls = 128;
        stats.triangleCount = 65536;
        stats.activeEntities = 42;
        stats.activeParticles = 256;
        profiler.RecordFrame(stats);
    }

    double rssMB = ProfilerPanel::GetProcessMemoryMB();
    // On macOS/Linux/Windows, resident process memory should be non-negative (and > 0 on supported OSes)
    assert(rssMB >= 0.0);
    std::printf("[PASS] TestProfilerPanel (RSS Memory = %.2f MB)\n", rssMB);
}

static void TestSceneSerializerRoundTrip() {
    const std::string tmpScene = (std::filesystem::temp_directory_path() / "bge_unit_test_scene.bge.json").string();
    std::filesystem::remove(tmpScene);

    // 1. Build scene with entities & components and serialize to JSON
    {
        Scene srcScene;
        entt::entity e1 = srcScene.CreateEntity("TestHero");
        auto& tc1 = srcScene.Registry().get<TransformComponent>(e1);
        tc1.Position = glm::vec3(4.5f, 1.25f, -8.0f);
        tc1.Scale = glm::vec3(1.0f, 2.0f, 1.0f);

        auto& ac1 = srcScene.Registry().emplace<AudioSourceComponent>(e1);
        ac1.AudioPath = "Sandbox/ArenaWaveShooter/Audio/laser.wav";
        ac1.Volume = 0.85f;
        ac1.Spatialize3D = true;
        ac1.Loop = false;

        SceneSerializer writer(srcScene);
        bool saved = writer.SerializeToJSON(tmpScene);
        assert(saved);
        assert(std::filesystem::exists(tmpScene));
    }

    // 2. Deserialize back into a fresh Scene and verify round-trip fidelity
    {
        Scene dstScene;
        SceneSerializer reader(dstScene);
        bool loaded = reader.DeserializeFromJSON(tmpScene);
        assert(loaded);

        bool foundHero = false;
        auto view = dstScene.Registry().view<TagComponent, TransformComponent>();
        for (auto entity : view) {
            const auto& tag = view.get<TagComponent>(entity);
            if (tag.Tag == "TestHero") {
                foundHero = true;
                const auto& tc = view.get<TransformComponent>(entity);
                assert(std::fabs(tc.Position.x - 4.5f) < 1e-3f);
                assert(std::fabs(tc.Position.y - 1.25f) < 1e-3f);
                assert(std::fabs(tc.Position.z - (-8.0f)) < 1e-3f);
                assert(std::fabs(tc.Scale.y - 2.0f) < 1e-3f);
            }
        }
        assert(foundHero);
    }

    std::filesystem::remove(tmpScene);
    std::printf("[PASS] TestSceneSerializerRoundTrip\n");
}

int main() {
    TestSpatialAudioEngine();
    TestProfilerPanel();
    TestSceneSerializerRoundTrip();
    std::printf("[ALL PASS] audio_profiler_serializer_test completed successfully.\n");
    return 0;
}
