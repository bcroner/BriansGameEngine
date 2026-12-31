#pragma once
#include <miniaudio.h>

namespace BGE {

// Opens the default output device. On machines without one (CI, servers) it falls back to a
// device-less engine, so sounds, voices and positions still work but nothing is audible.
inline bool InitAudioEngine(ma_engine& engine, bool& hasDevice) {
    ma_engine_config cfg = ma_engine_config_init();
    cfg.channels = 2;
    cfg.sampleRate = 48000;
    hasDevice = ma_engine_init(&cfg, &engine) == MA_SUCCESS;
    if (hasDevice) return true;
    cfg.noDevice = MA_TRUE;
    return ma_engine_init(&cfg, &engine) == MA_SUCCESS;
}

} // namespace BGE
