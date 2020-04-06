#pragma once

namespace gfx {
namespace GL {

void checkEGLError(const char* cmd, const char* file, int line);

#ifndef NDEBUG
#define CHECK_EGL_ERROR(cmd)                              \
  ([&]() {                                                \
    struct INLINE_CHECK_EGL_ERR_STRUCT {                  \
      ~INLINE_CHECK_EGL_ERR_STRUCT() {                    \
        gfx::GL::checkEGLError(#cmd, __FILE__, __LINE__); \
      }                                                   \
    } INLINE_CHECK_EGL_ERR_STRUCT_INST;                   \
    (void)INLINE_CHECK_EGL_ERR_STRUCT_INST;               \
    return cmd;                                           \
  }())
#else
#define CHECK_EGL_ERROR(cmd) (cmd)
#endif

}  // namespace GL
}  // namespace gfx
