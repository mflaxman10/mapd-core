#pragma once

#include <vulkan/vulkan.h>

#include "GfxDriver/Resources/ImageView.h"

namespace gfx {

class VulkanImageView : public ImageView {
 public:
  explicit VulkanImageView(const Texture2d& image, ImageAspect image_aspect);
  explicit VulkanImageView(const Texture2dArray& image_array, ImageAspect image_aspect);
  ~VulkanImageView() override;
  VulkanImageView() = delete;

  ResourceHandle getResourceHandle() const final {
    return reinterpret_cast<ResourceHandle>(vk_image_view_);
  }

 protected:
  VkImageView vk_image_view_;

  void initResource(ResourceHandle image_resource, PixelFormat pixel_format);

  void cleanupResourceBase() final;
  void makeEmpty() final;
};

};  // namespace gfx
