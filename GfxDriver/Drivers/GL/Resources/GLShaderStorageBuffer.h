#pragma once

#include "GfxDriver/Drivers/GL/Resources/GLLayoutBuffer.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/TypeGLSL.h"

namespace GfxDriver {
namespace GL {

class GLShaderStorageBuffer : public GLLayoutBuffer {
 public:
  explicit GLShaderStorageBuffer(
      const DeviceContext& device_ctx,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic)
      : GLLayoutBuffer(device_ctx,
                       ResourceType::kShaderStorageBuffer,
                       BufferType::kShaderStorageBuffer,
                       access_type,
                       access_freq){};

  explicit GLShaderStorageBuffer(
      const DeviceContext& device_ctx,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic)
      : GLLayoutBuffer(device_ctx,
                       ResourceType::kShaderStorageBuffer,
                       BufferType::kShaderStorageBuffer,
                       num_bytes,
                       access_type,
                       access_freq){};

  ~GLShaderStorageBuffer() override {}
};

}  // namespace GL
}  // namespace GfxDriver
