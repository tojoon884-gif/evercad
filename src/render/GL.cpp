#include "render/GL.h"

namespace gl {
#define MS_GL_DEFINE(ret, name, params) ret(MS_GLAPI* name) params = nullptr;
MS_GL_FUNCTIONS(MS_GL_DEFINE)
#undef MS_GL_DEFINE

bool load(GetProc getProc, const char** missing) {
    if (!getProc) return false;
    bool ok = true;
#define MS_GL_LOAD(ret, name, params)                                  \
    name = reinterpret_cast<decltype(name)>(getProc(#name));           \
    if (!name && ok) {                                                 \
        ok = false;                                                    \
        if (missing) *missing = #name;                                 \
    }
    MS_GL_FUNCTIONS(MS_GL_LOAD)
#undef MS_GL_LOAD
    return ok;
}
}  // namespace gl
