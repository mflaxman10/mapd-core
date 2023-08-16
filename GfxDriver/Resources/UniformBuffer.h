#pragma once

#include "GfxDriver/Resources/BufferWrapper.h"

namespace gfx {

class UniformBuffer : public BufferWrapper {
 public:
  explicit UniformBuffer(resource_ptr<Buffer> buffer)
      : BufferWrapper(std::move(buffer)) {}

  ~UniformBuffer() override = default;
};

}  // namespace gfx
