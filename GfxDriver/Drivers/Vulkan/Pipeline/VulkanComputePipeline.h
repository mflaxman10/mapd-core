#pragma once

#include "GfxDriver/Resources/Pipeline.h"

#include <vulkan/vulkan.h>
#include <vector>

namespace gfx {

class VulkanComputePipeline : public Pipeline {
 public:
  explicit VulkanComputePipeline(const DeviceContext& device_ctx,
                                 std::string_view resource_tracking_string,
                                 const Material* material);
  ~VulkanComputePipeline() override;

  ResourceHandle getResourceHandle() const final {
    return reinterpret_cast<ResourceHandle>(pipeline_);
  }

  Type getType() const final { return Type::kCompute; }
  DynamicStateBits getDynamicStateBits() const final;

  ResourceHandle getLayout() const final;

  void create() final;

 private:
  VkPipeline pipeline_;
  VkPipelineLayout pipeline_layout_;

  void cleanupResourceBase() final;
  void makeEmpty() final;
};

}  // namespace gfx
