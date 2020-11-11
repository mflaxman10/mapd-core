#pragma once

#include <cstdint>
#include <memory>

#include "GfxDriver/Resources/LayoutBuffer.h"
#include "GfxInterop/InteropMappedBufferDescriptor.h"

namespace QueryRenderer {

struct InteropBufferInfo {
  gfx::InteropMappedBufferDescriptor mapped_buffer_descriptor;
  const gfx::LayoutBuffer* layout_buffer;
  const int64_t invalid_key;
};

}  // namespace QueryRenderer
