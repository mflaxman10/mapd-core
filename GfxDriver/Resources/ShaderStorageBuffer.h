#pragma once

#include "GfxDriver/Resources/BufferWrapper.h"

#include "GfxDriver/Resources/BufferAllocator.h"

namespace gfx {

class ShaderStorageBuffer : public BufferWrapper {
 public:
  explicit ShaderStorageBuffer(std::string_view resource_tracking_string,
                               BufferAllocatorShPtr buffer_allocator,
                               const BufferCreateInfo& create_info,
                               std::optional<LoggingCallback> oom_logging_cb)
      : BufferWrapper(resource_tracking_string,
                      std::move(buffer_allocator),
                      create_info,
                      oom_logging_cb) {}

  ~ShaderStorageBuffer() override = default;
};

}  // namespace gfx
