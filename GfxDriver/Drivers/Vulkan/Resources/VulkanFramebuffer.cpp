#include "GfxDriver/Drivers/Vulkan/Resources/VulkanFramebuffer.h"

#include "GfxDriver/Drivers/Vulkan/Commands/StagingContext.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2d.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"

namespace gfx {

VulkanFramebuffer::VulkanFramebuffer(const VulkanDeviceContext& device_ctx,
                                     const RenderPass& render_pass,
                                     AttachmentManager& attachment_mgr,
                                     uint32_t width,
                                     uint32_t height,
                                     uint32_t num_samples)
    : Framebuffer{device_ctx, render_pass, attachment_mgr, width, height, num_samples}
    , vk_device_{*const_cast<VulkanDeviceContext*>(&device_ctx)}
    , render_pass_{render_pass}
    , vk_framebuffer_{VK_NULL_HANDLE} {
  initResource();
}

VulkanFramebuffer::~VulkanFramebuffer() {
  destroyResource();
  cleanupResource();
}

void VulkanFramebuffer::initResource() {
  std::vector<VkImageView> image_views;
  auto const& all_attachments = attachment_mgr_.getAllAttachments();
  image_views.reserve(all_attachments.size());
  for (auto const& attachment : all_attachments) {
    auto* vk_texture = static_cast<const VulkanTexture2d*>(
        attachment_mgr_.getAttachmentTexture(attachment));
    image_views.push_back(vk_texture->getImageView());
  }

  VkFramebufferCreateInfo framebuffer_ci = {};
  framebuffer_ci.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
  framebuffer_ci.renderPass =
      reinterpret_cast<VkRenderPass>(render_pass_.getResourceHandle());
  framebuffer_ci.attachmentCount = static_cast<uint32_t>(image_views.size());
  framebuffer_ci.pAttachments = image_views.data();
  framebuffer_ci.width = width_;
  framebuffer_ci.height = height_;
  framebuffer_ci.layers = 1;

  auto result = vkCreateFramebuffer(
      vk_device_.getHandle(), &framebuffer_ci, nullptr, &vk_framebuffer_);
  CHECK_VKRESULT(result, "creating Frambuffer");
}

void VulkanFramebuffer::destroyResource() {
  if (vk_framebuffer_ != VK_NULL_HANDLE) {
    vkDestroyFramebuffer(vk_device_.getHandle(), vk_framebuffer_, nullptr);
    vk_framebuffer_ = VK_NULL_HANDLE;
  }
}

void VulkanFramebuffer::resize(uint32_t width, uint32_t height) {
  // need to recreate the framebuffer since resize will invalidate all the imageviews
  destroyResource();
  width_ = width;
  height_ = height;
  auto const& all_attachments = attachment_mgr_.getAllAttachments();
  for (auto const& attachment : all_attachments) {
    attachment_mgr_.getAttachmentTexture(attachment)->resize(width, height);
  }
  initResource();
}

void VulkanFramebuffer::cleanupResourceBase() {
  destroyResource();
  makeEmpty();
}

void VulkanFramebuffer::makeEmpty() {
  vk_framebuffer_ = VK_NULL_HANDLE;
  attachment_mgr_.clear();
}

void VulkanFramebuffer::readPixels(const Attachment attachment,
                                   const uint32_t start_x,
                                   const uint32_t start_y,
                                   const uint32_t width,
                                   const uint32_t height,
                                   const PixelFormat pixel_format,
                                   void* data) {
  uint64_t pixel_data_size = width * height * pixelFormatDataSize(pixel_format);
  auto& staging = vk_device_.getStagingContext();
  auto* texture = attachment_mgr_.getAttachmentTexture(attachment);
  staging.getPixels(*static_cast<VulkanTexture2d*>(texture),
                    width,
                    height,
                    pixel_format,
                    ImageLayout::kAttachment,
                    ImageLayout::kAttachment,
                    static_cast<std::byte*>(data),
                    pixel_data_size,
                    false);
}

void VulkanFramebuffer::copyToFramebuffer(Framebuffer& dst_fbo,
                                          const Attachment src_attachment,
                                          const uint32_t src_x,
                                          const uint32_t src_y,
                                          const uint32_t src_width,
                                          const uint32_t src_height,
                                          const Attachment dst_attachment,
                                          const uint32_t dst_x,
                                          const uint32_t dst_y,
                                          const uint32_t dst_width,
                                          const uint32_t dst_height,
                                          const SamplerFilterMode filter) {
  // TODO: Use VkCmdBlitImage
}

}  // namespace gfx
