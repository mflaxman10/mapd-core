#include "GfxDriver/Resources/VertexBuffer.h"

namespace gfx {

VertexBuffer::VertexBuffer(resource_ptr<Buffer> buffer)
    : BufferWrapper(std::move(buffer))
    , primitive_assembly_dependency_{std::make_unique<PrimitiveAssemblyDependency>()} {}

void VertexBuffer::updateSubDataWithLayout(const void* data,
                                           const uint64_t num_bytes,
                                           const uint64_t offset_bytes,
                                           const BufferLayoutShPtr& layout) {
  BufferWrapper::updateSubDataWithLayout(data, num_bytes, offset_bytes, layout);
  primitive_assembly_dependency_->markPrimitiveAssembliesDirty();
}

}  // namespace gfx
