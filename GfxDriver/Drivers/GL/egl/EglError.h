#ifndef GFXDRIVER_GL_EGL_EGLERROR_H_
#define GFXDRIVER_GL_EGL_EGLERROR_H_

#include <stdexcept>

namespace GfxDriver {
namespace GL {

void checkEGLError(const char* cmd, const char* file, int line);

#ifndef NDEBUG
#define MAPD_CHECK_EGL_ERROR(cmd)                                                 \
  ([&]() {                                                                        \
    struct MAPD_EGL_ERR {                                                         \
      ~MAPD_EGL_ERR() { GfxDriver::GL::checkEGLError(#cmd, __FILE__, __LINE__); } \
    } MAPD_EGL_ERR_INST;                                                          \
    (void)MAPD_EGL_ERR_INST;                                                      \
    return cmd;                                                                   \
  }())
#else
#define MAPD_CHECK_EGL_ERROR(cmd) (cmd)
#endif

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_EGL_EGLERROR_H_
