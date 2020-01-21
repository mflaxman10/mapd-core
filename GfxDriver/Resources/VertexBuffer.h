#pragma once

#include "GfxDriver/Pipeline/PrimitiveAssemblyDependency.h"
#include "GfxDriver/Resources/LayoutBuffer.h"

namespace GfxDriver {

class VertexBuffer : public PrimitiveAssemblyDependency, public LayoutBuffer {
 public:
  explicit VertexBuffer(resource_ptr<Buffer> buffer);

  ~VertexBuffer() override;

  void updateSubDataWithLayout(const void* data,
                               const uint64_t num_bytes,
                               const uint64_t offset_bytes,
                               const BufferLayoutShPtr& layout) final;

 private:
  void makeEmpty() final;

  void markDirty() final { markPrimitiveAssembliesDirty(); }
};

}  // namespace GfxDriver
