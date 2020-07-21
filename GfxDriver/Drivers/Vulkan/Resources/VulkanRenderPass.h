#pragma once

#include "GfxDriver/Resources/RenderPass.h"

#include <vulkan/vulkan.h>

namespace gfx {

class VulkanRenderPass : public RenderPass {
 public:
  explicit VulkanRenderPass(const DeviceContext& device_ctx,
                            AttachmentManager& attachment_mgr,
                            const std::vector<SubpassDescriptor>& subpass_descriptors);
  ~VulkanRenderPass() override;

  // add subpass and return subpass index
  uint32_t getNumSubpasses() const override { return num_subpasses_; }

  ResourceHandle getResourceHandle() const override {
    return reinterpret_cast<ResourceHandle>(vk_render_pass_);
  }

 private:
  VkRenderPass vk_render_pass_;
  uint32_t num_subpasses_;

  void makeEmpty() override;
  void cleanupResourceBase() override;
};

}  // namespace gfx
