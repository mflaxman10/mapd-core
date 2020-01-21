#include "GfxDriver/Resources/VertexBuffer.h"

namespace GfxDriver {

VertexBuffer::VertexBuffer(resource_ptr<Buffer> buffer)
    : LayoutBuffer(std::move(buffer)) {}

VertexBuffer::~VertexBuffer() {
  cleanupResource();
}

void VertexBuffer::makeEmpty() {
  PrimitiveAssemblyDependency::removeAllDependents();
  LayoutBuffer::makeEmpty();
}

void VertexBuffer::updateSubDataWithLayout(const void* data,
                                           const uint64_t num_bytes,
                                           const uint64_t offset_bytes,
                                           const BufferLayoutShPtr& layout) {
  LayoutBuffer::updateSubDataWithLayout(data, num_bytes, offset_bytes, layout);
  markPrimitiveAssembliesDirty();
}

}  // namespace GfxDriver
