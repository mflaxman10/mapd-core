#pragma once

#include "GfxDriver/Resources/LayoutBuffer.h"

namespace GfxDriver {

class UniformBuffer : public LayoutBuffer {
 public:
  explicit UniformBuffer(Buffer* buffer) : LayoutBuffer(buffer) {}
  ~UniformBuffer() override {}
};

}  // namespace GfxDriver
