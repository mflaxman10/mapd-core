#pragma once

#include "GfxDriver/Drivers/GL/Resources/GLResource.h"
#include "GfxDriver/Resources/Pipeline.h"

namespace gfx {
namespace GL {

class GLComputePipeline : public Pipeline {
 public:
  explicit GLComputePipeline(const DeviceContext& device_ctx,
                             std::string_view resource_tracking_string,
                             const Material* material);
  ~GLComputePipeline() override;

  ResourceHandle getResourceHandle() const final { return 0u; }
  ResourceHandle getPipelineHandle(uint32_t) const final { return 0u; }
  ResourceHandle getLayout() const final { return 0u; }

  Type getType() const final { return Type::kCompute; }
  DynamicStateBits getDynamicStateBits() const final { return DynamicStateBits::kAll; }

  void bind() const;

 private:
  void cleanupResourceBase() final;
  void makeEmpty() final;

  friend class ::gfx::GL::GLResourceManager;
};

}  // namespace GL
}  // namespace gfx
