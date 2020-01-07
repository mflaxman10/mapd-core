#pragma once

#include "GfxDriver/Drivers/GL/Resources/GLLayoutBuffer.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/TypeGLSL.h"

namespace GfxDriver {
namespace GL {

class GLUniformBuffer : public GLLayoutBuffer {
 public:
  explicit GLUniformBuffer(const DeviceContext& device_ctx,
                           uint64_t num_bytes,
                           BufferAccessType access_type = BufferAccessType::kHostVisible,
                           BufferAccessFreq access_freq = BufferAccessFreq::kDynamic)
      : GLLayoutBuffer(device_ctx,
                       ResourceType::kUniformBuffer,
                       BufferType::kUniformBuffer,
                       num_bytes,
                       access_type,
                       access_freq){};

  ~GLUniformBuffer() override {}
};

}  // namespace GL
}  // namespace GfxDriver
