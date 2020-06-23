#pragma once

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

#include <stdexcept>

namespace gfx {

namespace GL {

#define BUFFER_OFFSET(i) ((char*)NULL + (i))

std::string getGLErrorStr();
std::string getGLErrorStr(const gl::GLenum err);
void checkGLError(std::string_view cmd, std::string_view file, int line);
void checkGLMemError(const char* file, int line);

#ifndef NDEBUG
// When going out of scope, checks for GL errors and throws an exception
class GLErrorGuard {
 public:
  explicit constexpr GLErrorGuard(std::string_view cmd,
                                  std::string_view file,
                                  int line) noexcept
      : cmd_{cmd}, file_{file}, line_{line} {}
  GLErrorGuard() = delete;
  ~GLErrorGuard() noexcept(false);

 private:
  std::string_view cmd_;
  std::string_view file_;
  int line_;
};

#define CHECK_GL_ERROR(cmd)                                      \
  ([&]() {                                                       \
    gfx::GL::GLErrorGuard error_guard(#cmd, __FILE__, __LINE__); \
    return cmd;                                                  \
  }())
#else
#define CHECK_GL_ERROR(cmd) (cmd)
#endif

#define CHECK_GL_MEMORY_ERROR() (checkGLMemError(__FILE__, __LINE__))

void defaultDebugCallback(gl::GLenum source,
                          gl::GLenum type,
                          gl::GLuint id,
                          gl::GLenum severity,
                          gl::GLsizei length,
                          const gl::GLchar* message,
                          const void* userParam);

struct GLScopeDisableExceptions {
  GLScopeDisableExceptions();
  ~GLScopeDisableExceptions();
};

}  // namespace GL

}  // namespace gfx
