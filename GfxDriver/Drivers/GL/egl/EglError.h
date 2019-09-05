#pragma once

namespace GfxDriver {
namespace GL {

void checkEGLError(const char* cmd, const char* file, int line);

#ifndef NDEBUG
#define CHECK_EGL_ERROR(cmd)                                                      \
  ([&]() {                                                                        \
    struct MAPD_EGL_ERR {                                                         \
      ~MAPD_EGL_ERR() { GfxDriver::GL::checkEGLError(#cmd, __FILE__, __LINE__); } \
    } MAPD_EGL_ERR_INST;                                                          \
    (void)MAPD_EGL_ERR_INST;                                                      \
    return cmd;                                                                   \
  }())
#else
#define CHECK_EGL_ERROR(cmd) (cmd)
#endif

}  // namespace GL
}  // namespace GfxDriver
