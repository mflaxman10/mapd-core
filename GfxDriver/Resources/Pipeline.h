#pragma once

#include "GfxDriver/Pipeline/PrimitiveAssembly.h"
#include "GfxDriver/Pipeline/Types.h"
#include "GfxDriver/Resources/Resource.h"
#include "GfxDriver/Resources/ResourcePtr.h"
#include "GfxDriver/Resources/Types.h"

namespace gfx {

class Pipeline : public Resource {
 public:
  enum Type { kGraphics, kCompute };
  enum DynamicStateBits { kNone = 0x00, kViewport = 0x01, kAll = 0xFFFF };

  explicit Pipeline(const DeviceContext& device_ctx,
                    std::string_view resource_tracking_string,
                    const PipelineDescriptor* pipeline_descriptor,
                    const Material* material,
                    const PrimitiveAssembly* primitive_assembly)
      : Resource(device_ctx, resource_tracking_string, ResourceType::kPipeline)
      , pipeline_descriptor_{pipeline_descriptor}
      , material_{material}
      , primitive_assembly_{primitive_assembly} {};
  Pipeline() = delete;
  ~Pipeline() override {}

  virtual Type getType() const = 0;
  virtual DynamicStateBits getDynamicStateBits() const = 0;

  const Material* getMaterial() const { return material_; }
  virtual ResourceHandle getLayout() const = 0;

  // Create API resource object (VkPipeline)
  virtual void create(const RenderPass& render_pass) {}  // for graphics
  virtual void create() {}                               // for compute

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

 protected:
  const PipelineDescriptor* pipeline_descriptor_;
  const Material* material_;
  const PrimitiveAssembly* primitive_assembly_;
};

}  // namespace gfx
