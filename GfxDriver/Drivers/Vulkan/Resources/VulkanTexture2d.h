#pragma once

#include <vulkan/vulkan.h>

#include "GfxDriver/Resources/Texture2d.h"
#include "GfxDriver/Types.h"

namespace gfx {

class VulkanTexture2d : public Texture2d {
 public:
  explicit VulkanTexture2d(const DeviceContext& device_ctx,
                           uint32_t width,
                           uint32_t height,
                           PixelFormat pixel_format,
                           uint32_t num_samples,
                           ImageUsageBits usage_bits,
                           TextureSamplerState sampler_state = TextureSamplerState(),
                           const void* pixel_data = nullptr);
  ~VulkanTexture2d() override;
  VulkanTexture2d() = delete;

  ResourceHandle getResourceHandle() const final {
    return reinterpret_cast<ResourceHandle>(vk_image_);
  }
  VkImage getImage() const { return vk_image_; }
  VkImageView getImageView() const { return vk_image_view_; }
  VkSampler getSampler() const { return vk_sampler_; }

  void clear(const PixelFormat pixelFormat, const void* pixel_data = nullptr) final;
  void clearRegion(const uint32_t start_x,
                   const uint32_t start_y,
                   const uint32_t width,
                   const uint32_t height,
                   const PixelFormat pixel_format,
                   const void* pixel_data = nullptr) final;

  void resize(const uint32_t width, const uint32_t height) final;

  void setPixels(const uint32_t width,
                 const uint32_t height,
                 const PixelFormat pixel_format,
                 const void* pixel_data,
                 const uint32_t start_x = 0,
                 const uint32_t start_y = 0) final;

  void getPixels(const PixelFormat pixel_format,
                 void* pixel_data,
                 const uint64_t buffer_size) override;

  void getPixels(const uint32_t width,
                 const uint32_t height,
                 const PixelFormat pixel_format,
                 void* pixel_data,
                 const uint64_t buffer_size,
                 const uint32_t start_x = 0,
                 const uint32_t start_y = 0) final;

 private:
  void initResource(const void* pixel_data) final;
  void cleanupResourceBase() final;
  void makeEmpty() final;

  VkImage vk_image_;
  VkImageView vk_image_view_;
  VkSampler vk_sampler_;
  VkImageUsageFlagBits vk_usage_bits_;

  VkDeviceMemory vk_device_memory_;
  VkMemoryRequirements vk_memory_requirements_;
};

}  // namespace gfx
