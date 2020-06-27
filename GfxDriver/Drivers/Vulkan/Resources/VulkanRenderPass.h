#pragma once

#include "GfxDriver/Resources/RenderPass.h"

#include <map>

#include <vulkan/vulkan.h>

namespace gfx {

class VulkanRenderPass : public RenderPass {
 public:
  explicit VulkanRenderPass(const DeviceContext& device_ctx,
                            const AttachmentManager& attachment_mgr,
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
  std::map<Framebuffer::Attachment, uint32_t> bind_point_to_attachment_map_;

  void makeEmpty() override;
  void cleanupResourceBase() override;
};

}  // namespace gfx
