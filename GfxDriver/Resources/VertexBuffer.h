#pragma once

#include "GfxDriver/Pipeline/PrimitiveAssemblyDependency.h"
#include "GfxDriver/Resources/LayoutBuffer.h"

namespace gfx {

class VertexBuffer : public PrimitiveAssemblyDependency, public LayoutBuffer {
 public:
  explicit VertexBuffer(resource_ptr<Buffer> buffer);

  ~VertexBuffer() override = default;

  void updateSubDataWithLayout(const void* data,
                               const uint64_t num_bytes,
                               const uint64_t offset_bytes,
                               const BufferLayoutShPtr& layout) override;

 private:
  void markDirty() override { markPrimitiveAssembliesDirty(); }
};

}  // namespace gfx
