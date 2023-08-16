#pragma once

#include "GfxDriver/Resources/BufferWrapper.h"

namespace gfx {

class ShaderStorageBuffer : public BufferWrapper {
 public:
  explicit ShaderStorageBuffer(resource_ptr<Buffer> buffer)
      : BufferWrapper(std::move(buffer)){};

  ~ShaderStorageBuffer() override = default;
};

}  // namespace gfx
