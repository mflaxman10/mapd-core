#pragma once

#include "GfxDriver/Resources/BufferWrapper.h"

namespace gfx {

class UniformBuffer : public BufferWrapper {
 public:
  explicit UniformBuffer(std::string_view resource_tracking_string,
                         BufferAllocatorShPtr buffer_allocator,
                         const BufferCreateInfo& create_info,
                         std::optional<LoggingCallback> oom_logging_cb)
      : BufferWrapper(resource_tracking_string,
                      std::move(buffer_allocator),
                      create_info,
                      oom_logging_cb) {}

  ~UniformBuffer() override = default;
};

}  // namespace gfx
