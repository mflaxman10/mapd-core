#ifndef RENDERING_GL_RESOURCES_GLSHADERSTORAGEBUFFER_H_
#define RENDERING_GL_RESOURCES_GLSHADERSTORAGEBUFFER_H_

#include "../TypeGL.h"
#include "GLBlockBuffer.h"
#include "Types.h"

namespace Rendering {
namespace GL {
namespace Resources {

class GLShaderStorageBuffer : public GLBlockBuffer {
 public:
  ~GLShaderStorageBuffer() {}

 private:
  explicit GLShaderStorageBuffer(
      const RendererWkPtr& rendererPtr,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC)
      : GLBlockBuffer(rendererPtr,
                      GLResourceType::SHADER_STORAGE_BUFFER,
                      GLBufferType::SHADER_STORAGE_BUFFER,
                      gl::GL_SHADER_STORAGE_BUFFER,
                      gl::GL_SHADER_STORAGE_BUFFER_BINDING,
                      accessType,
                      accessFreq){};

  explicit GLShaderStorageBuffer(
      const RendererWkPtr& rendererPtr,
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC)
      : GLBlockBuffer(rendererPtr,
                      GLResourceType::SHADER_STORAGE_BUFFER,
                      GLBufferType::SHADER_STORAGE_BUFFER,
                      gl::GL_SHADER_STORAGE_BUFFER,
                      gl::GL_SHADER_STORAGE_BUFFER_BINDING,
                      numBytes,
                      accessType,
                      accessFreq){};

  friend class ::Rendering::GL::GLResourceManager;
};

}  // namespace Resources
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_RESOURCES_GLSHADERSTORAGEBUFFER_H_
