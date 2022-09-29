#pragma once

#include "GfxDriver/Resources/LayoutBuffer.h"

namespace gfx {

class ShaderStorageBuffer : public LayoutBuffer {
 public:
  explicit ShaderStorageBuffer(resource_ptr<Buffer> buffer)
      : LayoutBuffer(std::move(buffer)){};

  ~ShaderStorageBuffer() override = default;
};

}  // namespace gfx
