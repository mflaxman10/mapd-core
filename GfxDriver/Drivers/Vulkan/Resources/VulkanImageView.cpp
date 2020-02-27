#include "GfxDriver/Drivers/Vulkan/Resources/VulkanImageView.h"

#include "GfxDriver/Drivers/Vulkan/Resources/Utils.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "GfxDriver/Resources/Texture2d.h"
#include "GfxDriver/Resources/Texture2dArray.h"

namespace gfx {

namespace {

VkImageAspectFlags image_aspect_to_vk_image_aspect_flags(ImageAspect image_aspect) {
  switch (image_aspect) {
    case ImageAspect::kColor:
      return VK_IMAGE_ASPECT_COLOR_BIT;
    case ImageAspect::kDepth:
      return VK_IMAGE_ASPECT_DEPTH_BIT;
    case ImageAspect::kStencil:
      return VK_IMAGE_ASPECT_STENCIL_BIT;
    case ImageAspect::kDepthStencil:
      return VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
    case ImageAspect::kCOUNT:
      CHECK(false);
  }
  return VkImageAspectFlags{};
}

}  // namespace

VulkanImageView::VulkanImageView(const Texture2d& image, ImageAspect image_aspect)
    : ImageView(image, image_aspect), vk_image_view_(VK_NULL_HANDLE) {
  initResource(image.getResourceHandle(), image.getPixelFormat());
}

VulkanImageView::VulkanImageView(const Texture2dArray& image_array,
                                 ImageAspect image_aspect)
    : ImageView(image_array, image_aspect), vk_image_view_(VK_NULL_HANDLE) {
  initResource(image_array.getResourceHandle(), image_array.getPixelFormat());
}

VulkanImageView::~VulkanImageView() {
  cleanupResource();
}

void VulkanImageView::initResource(ResourceHandle image_resource,
                                   PixelFormat pixel_format) {
  CHECK(image_resource);
  VkImage vk_image = reinterpret_cast<VkImage>(image_resource);

  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());

  VkImageViewCreateInfo view_info = {};
  view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
  view_info.image = vk_image;
  view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
  view_info.format = pixel_format_to_vk_format(pixel_format);

  view_info.subresourceRange.aspectMask =
      image_aspect_to_vk_image_aspect_flags(image_aspect_);
  view_info.subresourceRange.baseMipLevel = 0;
  view_info.subresourceRange.levelCount = 1;  // @TODO mip support
  view_info.subresourceRange.baseArrayLayer = 0;
  view_info.subresourceRange.layerCount = 1;

  VkResult result =
      vkCreateImageView(vk_device.getHandle(), &view_info, nullptr, &vk_image_view_);
  CHECK_VKRESULT(result, "creating image view");

  setUsable();
}

void VulkanImageView::cleanupResourceBase() {
  const VulkanDeviceContext& vk_device =
      static_cast<const VulkanDeviceContext&>(getDeviceContext());

  if (vk_image_view_ != VK_NULL_HANDLE) {
    vkDestroyImageView(vk_device.getHandle(), vk_image_view_, nullptr);
    vk_image_view_ = VK_NULL_HANDLE;
  }
}

void VulkanImageView::makeEmpty() {
  // nothing to do?
}

}  // namespace gfx
