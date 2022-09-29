#pragma once

#include "GfxDriver/Resources/LayoutBuffer.h"

namespace gfx {

class UniformBuffer : public LayoutBuffer {
 public:
  explicit UniformBuffer(resource_ptr<Buffer> buffer) : LayoutBuffer(std::move(buffer)) {}

  ~UniformBuffer() override = default;
};

}  // namespace gfx
