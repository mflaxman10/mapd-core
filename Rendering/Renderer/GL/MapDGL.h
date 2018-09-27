#ifndef RENDERING_GL_MAPDGL_H_
#define RENDERING_GL_MAPDGL_H_

#include <glbinding/gl/enum.h>
#include <glbinding/gl/types.h>

#include <stdexcept>

namespace Rendering {

namespace GL {

#define BUFFER_OFFSET(i) ((char*)NULL + (i))

std::string getGLErrorStr();
std::string getGLErrorStr(const gl::GLenum err);
void checkGLError(const char* cmd, const char* file, int line);
void checkGLMemError(const char* file, int line);

#ifndef NDEBUG
#define MAPD_CHECK_GL_ERROR(cmd)                                                \
  ([&]() {                                                                      \
    struct MAPD_GL_ERR {                                                        \
      ~MAPD_GL_ERR() { Rendering::GL::checkGLError(#cmd, __FILE__, __LINE__); } \
    } MAPD_GL_ERR_INST;                                                         \
    (void)MAPD_GL_ERR_INST;                                                     \
    return cmd;                                                                 \
  }())
#else
#define MAPD_CHECK_GL_ERROR(cmd) (cmd)
#endif

#define MAPD_CHECK_GL_MEMORY_ERROR() (checkGLMemError(__FILE__, __LINE__))

void defaultDebugCallback(gl::GLenum source,
                          gl::GLenum type,
                          gl::GLuint id,
                          gl::GLenum severity,
                          gl::GLsizei length,
                          const gl::GLchar* message,
                          const void* userParam);

}  // namespace GL

}  // namespace Rendering

#endif  // RENDERING_GL_MAPDGL_H_
