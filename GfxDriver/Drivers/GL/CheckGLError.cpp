#include <glbinding-aux/types_to_string.h>
#include <glbinding/gl/functions.h>

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/RenderError.h"

using namespace gl;

namespace gfx {
namespace GL {

thread_local bool g_enable_exceptions = true;

std::string getGLErrorStr(const GLenum err) {
  if (err != GL_NO_ERROR) {
    switch (err) {
      case GL_INVALID_ENUM:
        return "GL_INVALID_ENUM";
      case GL_INVALID_VALUE:
        return "GL_INVALID_VALUE";
      case GL_INVALID_OPERATION:
        return "GL_INVALID_OPERATION";
      case GL_INVALID_FRAMEBUFFER_OPERATION:
        return "GL_INVALID_FRAMEBUFFER_OPERATION";
      case GL_OUT_OF_MEMORY:
        return "GL_OUT_OF_MEMORY";
      case GL_STACK_UNDERFLOW:
        return "GL_STACK_UNDERFLOW";
      case GL_STACK_OVERFLOW:
        return "GL_STACK_OVERFLOW";
      default: {
        std::stringstream ss;
        ss << std::hex << err;
        return "(unknown gl error: " + ss.str() + ")";
      }
    }
  }

  return "";
}

#ifndef NDEBUG
GLErrorGuard::~GLErrorGuard() noexcept(false) {
  gfx::GL::checkGLError(cmd_, file_, line_);
}
#endif  // #ifndef NDEBUG

std::string getGLErrorStr() {
  return getGLErrorStr(glGetError());
}

GLScopeDisableExceptions::GLScopeDisableExceptions() {
  g_enable_exceptions = false;
}

GLScopeDisableExceptions::~GLScopeDisableExceptions() {
  g_enable_exceptions = true;
}

void checkGLError(std::string_view cmd, std::string_view file, int line) {
  const GLenum err = glGetError();
  if (err != GL_NO_ERROR) {
    std::string errStr = getGLErrorStr(err);
    if (g_enable_exceptions) {
      if (err != GL_OUT_OF_MEMORY) {
        THROW_RUNTIME_EX(std::string(cmd) + ": Error " + errStr + " - " +
                         std::string(file) + ":" + std::to_string(line));
      } else {
        LOG(ERROR) << errStr << " OpenGL error - " << cmd << ": " << file << ":" << line;
        throw ::gfx::OutOfGpuMemoryError(errStr + " OpenGL error");
      }
    } else {
      LOG(WARNING) << errStr << " OpenGL error with exceptions disabled - " << cmd << ": "
                   << file << ":" << line;
    }
  }
}

void checkGLMemError(const char* file, int line) {
  GLenum err = GL_NO_ERROR;

  bool errorsLogged = false;
  while ((err = glGetError()) != GL_NO_ERROR) {
    if (err != GL_OUT_OF_MEMORY && !errorsLogged) {
      LOG(WARNING) << "More than 1 OpenGL error found in error stack when checking for "
                      "GL_OUT_OF_MEMORY errors. It is "
                      "recommended to run with a debug build to activate full opengl "
                      "error checking. The error at the "
                      "top the stack is: "
                   << getGLErrorStr(err);
      errorsLogged = true;
    }
  }
  if (g_enable_exceptions) {
    if (err == GL_OUT_OF_MEMORY) {
      LOG(ERROR) << "GL_OUT_OF_MEMORY OpenGL error - " << file << ":" << line;
      throw ::gfx::OutOfGpuMemoryError("GL_OUT_OF_MEMORY OpenGL error");
    }
  } else {
    LOG(WARNING) << "GLMemError with exceptions disabled - " << file << ":" << line;
  }
}

const char* debugEnumToString(GLenum e) {
  switch (e) {
    case GL_DEBUG_SOURCE_API:
      return "API";
    case GL_DEBUG_SOURCE_WINDOW_SYSTEM:
      return "WINDOW SYSTEM";
    case GL_DEBUG_SOURCE_SHADER_COMPILER:
      return "SHADER COMPILER";
    case GL_DEBUG_SOURCE_THIRD_PARTY:
      return "THIRD PARTY";
    case GL_DEBUG_SOURCE_APPLICATION:
      return "APPLICATION";
    case GL_DEBUG_SOURCE_OTHER:
      return "OTHER";
    case GL_DEBUG_TYPE_ERROR:
      return "ERROR";
    case GL_DEBUG_TYPE_DEPRECATED_BEHAVIOR:
      return "DEPRECATED BEHAVIOR";
    case GL_DEBUG_TYPE_UNDEFINED_BEHAVIOR:
      return "UNDEFINED BEHAVIOR";
    case GL_DEBUG_TYPE_PORTABILITY:
      return "PORTABILITY";
    case GL_DEBUG_TYPE_PERFORMANCE:
      return "PERFORMANCE";
    case GL_DEBUG_TYPE_MARKER:
      return "MARKER";
    case GL_DEBUG_TYPE_PUSH_GROUP:
      return "PUSH GROUP";
    case GL_DEBUG_TYPE_POP_GROUP:
      return "POP GROUP";
    case GL_DEBUG_TYPE_OTHER:
      return "OTHER";
    case GL_DEBUG_SEVERITY_HIGH:
      return "HIGH";
    case GL_DEBUG_SEVERITY_MEDIUM:
      return "MEDIUM";
    case GL_DEBUG_SEVERITY_LOW:
      return "LOW";
    case GL_DEBUG_SEVERITY_NOTIFICATION:
      return "NOTIFICATION";
    default:
      break;
  }
  return "(unknown)";
}

void defaultDebugCallback(GLenum source,
                          GLenum type,
                          GLuint id,
                          GLenum severity,
                          GLsizei length,
                          const GLchar* message,
                          const void* userParam) {
  // message string may not be terminated
  std::string smessage;
  if (length < 0) {
    smessage = message;
  } else {
    for (GLsizei i = 0; i < length; i++) {
      smessage.push_back(message[i]);
    }
  }

  // build report
  std::string report = "GL : ";
  report += debugEnumToString(source);
  report += ", ";
  report += debugEnumToString(type);
  report += ", ID ";
  report += std::to_string(id);
  report += ", ";
  report += debugEnumToString(severity);
  report += " : ";
  report += smessage;

  // log it
  switch (severity) {
    case GL_DEBUG_SEVERITY_HIGH:
      LOG(ERROR) << report;
      break;
    case GL_DEBUG_SEVERITY_MEDIUM:
      LOG(WARNING) << report;
      break;
    case GL_DEBUG_SEVERITY_LOW:
    case GL_DEBUG_SEVERITY_NOTIFICATION:
      LOG(INFO) << report;
      break;
    default:
      break;
  }
}

}  // namespace GL

}  // namespace gfx
