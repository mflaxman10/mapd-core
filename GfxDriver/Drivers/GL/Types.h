#pragma once

#include <memory>

namespace GfxDriver {
namespace GL {

class OpenGLContext;
using OpenGLContextShPtr = std::shared_ptr<OpenGLContext>;

class GLResourceManager;
using GLResourceManagerUqPtr = std::unique_ptr<GLResourceManager>;

class GLProfiler;
using GLProfilerShPtr = std::shared_ptr<GLProfiler>;

}  // namespace GL
}  // namespace GfxDriver
