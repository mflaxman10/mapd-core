#pragma once

#include <cstdint>

namespace QueryRenderer {

struct InteropBufferHandle {
  // TODO(croot): consider using std::byte* here when we move to CUDA 11, which has c++17
  // support. See: https://omnisci.atlassian.net/browse/BE-5248
  int8_t* handle = nullptr;
  uint64_t mapped_byte_size = 0;
};

struct PolyInteropBufferHandles {
  InteropBufferHandle vbo_handle;
  InteropBufferHandle line_indirect_vbo_handle;
  InteropBufferHandle poly_indirect_vbo_handle;
  InteropBufferHandle bounds_indirect_vbo_handle;
  InteropBufferHandle ssbo_handle;
};

struct LineInteropBufferHandles {
  InteropBufferHandle vbo_handle;
  InteropBufferHandle line_indirect_vbo_handle;
  InteropBufferHandle ssbo_handle;
};

}  // namespace QueryRenderer
