#include "generative_bridge/BriansEngineNarrativeBridge.hpp"
#include "generative_bridge/BriansCinemaAssetLoader.hpp"
#include <cassert>
#include <cmath>
#include <iostream>

int main() {
    using namespace brians_engine::narrative;
    using namespace brians_engine::cinema;

    // 1. Ingest live controller telemetry from GenerativeGaming (:8001/blueprint)
    NarrativeBridgeClient narrative_client;
    const char* gg_json =
        R"({"button":"Y","act":3,"tension":0.88,"stability":0.35,"render_parameters":{"fog_density":0.0904,"audio_lowpass_hz":11600}})";
    assert(narrative_client.ingest_json(gg_json));
    auto nav = narrative_client.snapshot();
    assert(nav.act == 3 && nav.audio_lowpass_hz == 11600);

    // 2. Ingest curated 3SAT scene assets from GenerativeCinema (:8080/scene.json)
    CuratedCinemaScene scene;
    const char* gc_json =
        R"({"act":3,"tension":0.88,"stability":0.35,"environment_mesh":"env_orbital_station_deck.glb","lighting_lut":"lut_cold_tungsten_hdr10.cube","weather_profile":"torrential_rain_physx","protagonist_wardrobe":"trenchcoat_weathered","audio_gain_left":0.42,"audio_gain_right":0.18})";
    assert(BriansCinemaAssetLoader::parse_scene_json(gc_json, scene));
    assert(scene.act == nav.act);
    assert(scene.environment_mesh == "env_orbital_station_deck.glb");
    assert(scene.weather_profile == "torrential_rain_physx");

    std::cout << "[PASS] BriansGameEngine: Unified GenerativeGaming + GenerativeCinema C++20 bridge verified.\n";
    return 0;
}
