#include "gl.h"
#include <cstdio>

#if !NL_GLES
#define NL_GL_DEFINE(ret, name, args) ret(*nl_##name) args = nullptr;
NL_GL_FUNCS(NL_GL_DEFINE)
#undef NL_GL_DEFINE

namespace nl {
bool glLoadWith(void* (*getProc)(const char*)) {
    bool ok = true;
#define NL_GL_LOAD(ret, name, args)                                  \
    nl_##name = reinterpret_cast<ret(*) args>(getProc(#name));       \
    if (!nl_##name) { std::fprintf(stderr, "GL: missing %s\n", #name); ok = false; }
    NL_GL_FUNCS(NL_GL_LOAD)
#undef NL_GL_LOAD
    return ok;
}
}  // namespace nl
#endif
