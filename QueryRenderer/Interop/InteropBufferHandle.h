#pragma once

#include "GfxInterop/InteropMappedBufferDescriptor.h"

namespace QueryRenderer {

using gfx::InteropMappedBufferDescriptor;

struct PolyInteropBufferHandles {
  InteropMappedBufferDescriptor vbo_handle;
  InteropMappedBufferDescriptor line_indirect_vbo_handle;
  InteropMappedBufferDescriptor poly_indirect_vbo_handle;
  InteropMappedBufferDescriptor bounds_indirect_vbo_handle;
  InteropMappedBufferDescriptor ssbo_handle;
  InteropMappedBufferDescriptor poly_rowids_ssbo_handle;
};

struct LineInteropBufferHandles {
  InteropMappedBufferDescriptor vbo_handle;
  InteropMappedBufferDescriptor line_indirect_vbo_handle;
  InteropMappedBufferDescriptor ssbo_handle;
};

struct RasterMeshInteropBufferHandles {
  InteropMappedBufferDescriptor vbo_handle;
  InteropMappedBufferDescriptor ibo_handle;
};

}  // namespace QueryRenderer
