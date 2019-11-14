#ifndef GFXDRIVER_GL_RESOURCES_GLSHADERSTORAGEBUFFER_H_
#define GFXDRIVER_GL_RESOURCES_GLSHADERSTORAGEBUFFER_H_

#include "GLBlockBuffer.h"
#include "GfxDriver/TypeGLSL.h"
#include "Types.h"

namespace GfxDriver {
namespace GL {

class GLShaderStorageBuffer : public GLBlockBuffer {
 public:
  explicit GLShaderStorageBuffer(
      const DeviceContext& deviceCtx,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic)
      : GLBlockBuffer(deviceCtx,
                      ResourceType::kShaderStorageBuffer,
                      BufferType::kShaderStorageBuffer,
                      gl::GL_SHADER_STORAGE_BUFFER,
                      gl::GL_SHADER_STORAGE_BUFFER_BINDING,
                      accessType,
                      accessFreq){};

  explicit GLShaderStorageBuffer(
      const DeviceContext& deviceCtx,
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic)
      : GLBlockBuffer(deviceCtx,
                      ResourceType::kShaderStorageBuffer,
                      BufferType::kShaderStorageBuffer,
                      gl::GL_SHADER_STORAGE_BUFFER,
                      gl::GL_SHADER_STORAGE_BUFFER_BINDING,
                      numBytes,
                      accessType,
                      accessFreq){};

  ~GLShaderStorageBuffer() override {}
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_RESOURCES_GLSHADERSTORAGEBUFFER_H_
