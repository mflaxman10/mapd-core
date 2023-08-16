#pragma once

#include "GfxDriver/Resources/BufferWrapper.h"

#include <memory>

#include "GfxDriver/Pipeline/PrimitiveAssemblyDependency.h"

namespace gfx {

class VertexBuffer : public BufferWrapper {
 public:
  explicit VertexBuffer(resource_ptr<Buffer> buffer);

  ~VertexBuffer() override = default;

  void updateSubDataWithLayout(const void* data,
                               const uint64_t num_bytes,
                               const uint64_t offset_bytes,
                               const BufferLayoutShPtr& layout) override;

  PrimitiveAssemblyDependency* getPrimitiveAssemblyDependency() const {
    return primitive_assembly_dependency_.get();
  }

 private:
  std::unique_ptr<PrimitiveAssemblyDependency> primitive_assembly_dependency_;

  void markDirty() override {
    primitive_assembly_dependency_->markPrimitiveAssembliesDirty();
  }
};

}  // namespace gfx
