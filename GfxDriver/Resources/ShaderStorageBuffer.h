#pragma once

#include "GfxDriver/Resources/LayoutBuffer.h"

namespace GfxDriver {

class ShaderStorageBuffer : public LayoutBuffer {
 public:
  explicit ShaderStorageBuffer(Buffer* buffer) : LayoutBuffer(buffer){};

  ~ShaderStorageBuffer() override {}
};

}  // namespace GfxDriver
