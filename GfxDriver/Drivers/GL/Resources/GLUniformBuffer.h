#ifndef GFXDRIVER_GL_RESOURCES_GLUNIFORMBUFFER_H_
#define GFXDRIVER_GL_RESOURCES_GLUNIFORMBUFFER_H_

#include "../TypeGL.h"
#include "GLBlockBuffer.h"
#include "Types.h"

namespace GfxDriver {
namespace GL {

class GLUniformBuffer : public GLBlockBuffer {
 public:
  ~GLUniformBuffer() {}

 private:
  explicit GLUniformBuffer(const DeviceContextWkPtr& deviceCtxPtr,
                           BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
                           BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC)
      : GLBlockBuffer(deviceCtxPtr,
                      GLResourceType::UNIFORM_BUFFER,
                      GLBufferType::UNIFORM_BUFFER,
                      gl::GL_UNIFORM_BUFFER,
                      gl::GL_UNIFORM_BUFFER_BINDING,
                      accessType,
                      accessFreq){};

  explicit GLUniformBuffer(const DeviceContextWkPtr& deviceCtxPtr,
                           uint64_t numBytes,
                           BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
                           BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC)
      : GLBlockBuffer(deviceCtxPtr,
                      GLResourceType::UNIFORM_BUFFER,
                      GLBufferType::UNIFORM_BUFFER,
                      gl::GL_UNIFORM_BUFFER,
                      gl::GL_UNIFORM_BUFFER_BINDING,
                      numBytes,
                      accessType,
                      accessFreq){};

  friend class ::GfxDriver::GL::GLResourceManager;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLUNIFORMBUFFER_H_
