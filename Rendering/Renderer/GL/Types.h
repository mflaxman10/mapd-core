#ifndef RENDERING_GL_TYPES_H_
#define RENDERING_GL_TYPES_H_

#include "../../Types.h"

#include <memory>

namespace Rendering {

namespace GL {

class OpenGLContext;
using OpenGLContextShPtr = std::shared_ptr<OpenGLContext>;
using OpenGLContextWkPtr = std::weak_ptr<OpenGLContext>;

class GLResourceManager;
using GLResourceManagerShPtr = std::shared_ptr<GLResourceManager>;
using GLResourceManagerWkPtr = std::weak_ptr<GLResourceManager>;

class GLProfiler;
using GLProfilerShPtr = std::shared_ptr<GLProfiler>;

struct BaseTypeGL;
using TypeGLUqPtr = std::unique_ptr<BaseTypeGL>;
using TypeGLShPtr = std::shared_ptr<BaseTypeGL>;

using MajorMinorPair = std::pair<int32_t, int32_t>;

using ResourceId = uint32_t;
using UniqueResourceId = std::pair<DeviceId, ResourceId>;

std::string to_string(const UniqueResourceId& id);

}  // namespace GL

}  // namespace Rendering

#endif  // RENDERING_GL_TYPES_H_
