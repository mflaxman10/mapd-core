#pragma once

#include <memory>

#include "GfxDriver/Drivers/GL/MapDGL.h"
#include "GfxDriver/Types.h"

namespace GfxDriver {
namespace GL {

class OpenGLContext;
using OpenGLContextShPtr = std::shared_ptr<OpenGLContext>;

class GLResourceManager;
using GLResourceManagerUqPtr = std::unique_ptr<GLResourceManager>;

class GLProfiler;
using GLProfilerShPtr = std::shared_ptr<GLProfiler>;

struct BaseTypeGL;
using TypeGLUqPtr = std::unique_ptr<BaseTypeGL>;
using TypeGLShPtr = std::shared_ptr<BaseTypeGL>;

}  // namespace GL
}  // namespace GfxDriver
