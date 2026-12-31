#pragma once
// One place that decides where OpenGL 3.3 core entry points come from.
// macOS ships them in the system framework; Linux and Windows load them through glad.
#if defined(__APPLE__)
    #ifndef GL_SILENCE_DEPRECATION
        #define GL_SILENCE_DEPRECATION
    #endif
    #include <OpenGL/gl3.h>
#else
    #include <glad/gl.h>
#endif

namespace BGE::Platform {

using GLProcLoader = void (*(*)(const char*))();

// Call once after making a context current. Returns false if GL 3.3 is unavailable.
bool LoadGL(GLProcLoader loader);

} // namespace BGE::Platform
