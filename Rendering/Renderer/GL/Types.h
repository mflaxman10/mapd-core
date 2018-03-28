#ifndef RENDERING_GL_TYPES_H_
#define RENDERING_GL_TYPES_H_

#include <memory>
#include "../../Types.h"

namespace Rendering {

namespace GL {

class GLRenderer;
using GLRendererUqPtr = std::unique_ptr<GLRenderer>;
using GLRendererShPtr = std::shared_ptr<GLRenderer>;
using GLRendererWkPtr = std::weak_ptr<GLRenderer>;

class GLResourceManager;
using GLResourceManagerShPtr = std::shared_ptr<GLResourceManager>;
using GLResourceManagerWkPtr = std::weak_ptr<GLResourceManager>;

class GLWindow;
using GLWindowUqPtr = std::unique_ptr<GLWindow>;
using GLWindowShPtr = std::shared_ptr<GLWindow>;

class GLProfiler;
using GLProfilerUqPtr = std::unique_ptr<GLProfiler>;
using GLProfilerShPtr = std::shared_ptr<GLProfiler>;

struct BaseTypeGL;
using TypeGLUqPtr = std::unique_ptr<BaseTypeGL>;
using TypeGLShPtr = std::shared_ptr<BaseTypeGL>;

using ResourceId = uint32_t;
using UniqueResourceId = std::pair<RendererId, ResourceId>;

std::string to_string(const UniqueResourceId& id);

}  // namespace GL

}  // namespace Rendering

#endif  // RENDERING_GL_TYPES_H_
