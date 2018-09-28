#ifndef GFXDRIVER_GL_RESOURCES_GLSHADERSTORAGEBUFFER_H_
#define GFXDRIVER_GL_RESOURCES_GLSHADERSTORAGEBUFFER_H_

#include "../TypeGL.h"
#include "GLBlockBuffer.h"
#include "Types.h"

namespace GfxDriver {
namespace GL {

class GLShaderStorageBuffer : public GLBlockBuffer {
 public:
  ~GLShaderStorageBuffer() {}

 private:
  explicit GLShaderStorageBuffer(
      const DeviceContextWkPtr& deviceCtxPtr,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC)
      : GLBlockBuffer(deviceCtxPtr,
                      GLResourceType::SHADER_STORAGE_BUFFER,
                      GLBufferType::SHADER_STORAGE_BUFFER,
                      gl::GL_SHADER_STORAGE_BUFFER,
                      gl::GL_SHADER_STORAGE_BUFFER_BINDING,
                      accessType,
                      accessFreq){};

  explicit GLShaderStorageBuffer(
      const DeviceContextWkPtr& deviceCtxPtr,
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC)
      : GLBlockBuffer(deviceCtxPtr,
                      GLResourceType::SHADER_STORAGE_BUFFER,
                      GLBufferType::SHADER_STORAGE_BUFFER,
                      gl::GL_SHADER_STORAGE_BUFFER,
                      gl::GL_SHADER_STORAGE_BUFFER_BINDING,
                      numBytes,
                      accessType,
                      accessFreq){};

  friend class ::GfxDriver::GL::GLResourceManager;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLSHADERSTORAGEBUFFER_H_
