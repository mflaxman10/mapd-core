#pragma once

#include <cstdint>
#include <memory>

#include "GfxDriver/Resources/BufferWrapper.h"
#include "GfxInterop/BufferMemoryDescriptor.h"

namespace QueryRenderer {

struct InteropBufferInfo {
  gfx::BufferMemoryDescriptor mapped_buffer_descriptor;
  const gfx::BufferWrapper* layout_buffer;
  const int64_t invalid_key;
};

}  // namespace QueryRenderer
