#include <emscripten/emscripten.h>
#include <emscripten/html5.h>
#include <GLES3/gl3.h>
#include <cmath>

static float g_Time = 0.0f;

static void MainLoop() {
    g_Time += 0.016f;
    float r = 0.12f + 0.06f * std::sin(g_Time);
    float g = 0.16f + 0.08f * std::cos(g_Time * 0.7f);
    glClearColor(r, g, 0.26f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

int main() {
    EmscriptenWebGLContextAttributes attrs;
    emscripten_webgl_init_context_attributes(&attrs);
    attrs.majorVersion = 2;
    attrs.minorVersion = 0;
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE ctx = emscripten_webgl_create_context("#canvas", &attrs);
    emscripten_webgl_make_context_current(ctx);
    emscripten_set_main_loop(MainLoop, 0, 1);
    return 0;
}
