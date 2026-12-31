#if !defined(__APPLE__)
    #define GLAD_GL_IMPLEMENTATION
#endif
#include "GL.hpp"

namespace BGE::Platform {

bool LoadGL(GLProcLoader loader) {
#if defined(__APPLE__)
    (void)loader;
    return true;
#else
    const int version = gladLoadGL(reinterpret_cast<GLADloadfunc>(loader));
    return version >= GLAD_MAKE_VERSION(3, 3);
#endif
}

} // namespace BGE::Platform
