#ifndef RENDERING_GL_RESOURCES_GLUNIFORMBUFFER_H_
#define RENDERING_GL_RESOURCES_GLUNIFORMBUFFER_H_

#include "../TypeGL.h"
#include "GLBlockBuffer.h"
#include "Types.h"

namespace Rendering {
namespace GL {
namespace Resources {

class GLUniformBuffer : public GLBlockBuffer {
 public:
  ~GLUniformBuffer() {}

 private:
  explicit GLUniformBuffer(const RendererWkPtr& rendererPtr,
                           BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
                           BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC)
      : GLBlockBuffer(rendererPtr,
                      GLResourceType::UNIFORM_BUFFER,
                      GLBufferType::UNIFORM_BUFFER,
                      gl::GL_UNIFORM_BUFFER,
                      gl::GL_UNIFORM_BUFFER_BINDING,
                      accessType,
                      accessFreq){};

  explicit GLUniformBuffer(const RendererWkPtr& rendererPtr,
                           uint64_t numBytes,
                           BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
                           BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC)
      : GLBlockBuffer(rendererPtr,
                      GLResourceType::UNIFORM_BUFFER,
                      GLBufferType::UNIFORM_BUFFER,
                      gl::GL_UNIFORM_BUFFER,
                      gl::GL_UNIFORM_BUFFER_BINDING,
                      numBytes,
                      accessType,
                      accessFreq){};

  friend class ::Rendering::GL::GLResourceManager;
};

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_RESOURCES_GLUNIFORMBUFFER_H_
