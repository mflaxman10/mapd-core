#pragma once

#include <vulkan/vulkan.h>

#include "GfxDriver/Resources/ImageSampler.h"

namespace gfx {

class VulkanImageSampler : public ImageSampler {
 public:
  explicit VulkanImageSampler(const Texture2d& image);
  explicit VulkanImageSampler(const Texture2dArray& image_array);
  ~VulkanImageSampler() override;
  VulkanImageSampler() = delete;

  ResourceHandle getResourceHandle() const final {
    return reinterpret_cast<ResourceHandle>(vk_sampler_);
  }

 protected:
  VkSampler vk_sampler_;

  void initResource();

  void cleanupResourceBase() final;
  void makeEmpty() final;
};

};  // namespace gfx
