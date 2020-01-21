#pragma once

#include "GfxDriver/Resources/LayoutBuffer.h"

namespace GfxDriver {

class ShaderStorageBuffer : public LayoutBuffer {
 public:
  explicit ShaderStorageBuffer(resource_ptr<Buffer> buffer)
      : LayoutBuffer(std::move(buffer)){};

  ~ShaderStorageBuffer() override {}
};

}  // namespace GfxDriver
