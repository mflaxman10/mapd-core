#pragma once

#include <cstdint>
#include <memory>

#ifdef HAVE_CUDA
#include <thrust/device_ptr.h>
#endif

#include "GfxDriver/Drivers/GL/Resources/Types.h"

namespace QueryRenderer {

struct InteropBufferDescriptor {
#ifdef HAVE_CUDA
  ::thrust::device_ptr<int8_t> thrust_data_ptr;
#endif  // HAVE_CUDA
  const uint64_t num_bytes;
  const gfx::LayoutBuffer* layout_buffer;
  const std::shared_ptr<int64_t> invalid_key;
};

}  // namespace QueryRenderer
