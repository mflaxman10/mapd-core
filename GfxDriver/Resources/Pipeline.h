#pragma once

#include "GfxDriver/Pipeline/PrimitiveAssembly.h"
#include "GfxDriver/Pipeline/Types.h"
#include "GfxDriver/Resources/Resource.h"
#include "GfxDriver/Resources/ResourcePtr.h"
#include "GfxDriver/Resources/Types.h"

namespace gfx {

class Pipeline : public Resource {
 public:
  enum DynamicStateBits { kNone = 0x00, kViewport = 0x01, kAll = 0xFFFF };

  explicit Pipeline(const DeviceContext& device_ctx,
                    const PipelineDescriptor* pipeline_descriptor,
                    const Material* material,
                    const PrimitiveAssembly* primitive_assembly,
                    const IndirectDrawVertexBuffer* indirect_draw_vertex_buffer,
                    const IndirectDrawIndexBuffer* indirect_draw_index_buffer)
      : Resource(device_ctx, ResourceType::kPipeline)
      , pipeline_descriptor_{pipeline_descriptor}
      , material_{material}
      , primitive_assembly_{primitive_assembly}
      , indirect_draw_vertex_buffer_{indirect_draw_vertex_buffer}
      , indirect_draw_index_buffer_{indirect_draw_index_buffer} {};
  Pipeline() = delete;
  ~Pipeline() override {}

  virtual DynamicStateBits getDynamicStateBits() const = 0;

  const Material* getMaterial() const { return material_; }

  virtual void bind() const = 0;
  virtual void compare() const = 0;

  // Create API resource object (VkPipeline)
  virtual void create(const RenderPass& render_pass) {}

  PrimitiveTopology getTopology() const {
    if (primitive_assembly_) {
      return primitive_assembly_->getTopology();
    } else {
      return PrimitiveTopology::kTriangleList;
    }
  }

  void updatePipelineDescriptor(const PipelineDescriptor* pipeline_descriptor) {
    pipeline_descriptor_ = pipeline_descriptor;
  }

  void updateMaterial(const Material* material) { material_ = material; }

  void updatePrimitiveAssembly(const PrimitiveAssembly* primitive_assembly) {
    primitive_assembly_ = primitive_assembly;
  }

  void updateIndirectDrawVertexBuffer(const IndirectDrawVertexBuffer* buffer) {
    indirect_draw_vertex_buffer_ = buffer;
    indirect_draw_index_buffer_ = nullptr;
  }

  void updateIndirectDrawIndexBuffer(const IndirectDrawIndexBuffer* buffer) {
    indirect_draw_index_buffer_ = buffer;
    indirect_draw_vertex_buffer_ = nullptr;
  }

 protected:
  const PipelineDescriptor* pipeline_descriptor_;
  const Material* material_;
  const PrimitiveAssembly* primitive_assembly_;
  const IndirectDrawVertexBuffer* indirect_draw_vertex_buffer_;
  const IndirectDrawIndexBuffer* indirect_draw_index_buffer_;
};

}  // namespace gfx
