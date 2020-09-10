#pragma once

#include <vulkan/vulkan.h>

#include "GfxDriver/Resources/Texture2dArray.h"
#include "GfxDriver/Types.h"

#include <vector>

namespace gfx {

class VulkanTexture2dArray : public Texture2dArray {
 public:
  explicit VulkanTexture2dArray(
      const DeviceContext& device_ctx,
      uint32_t width,
      uint32_t height,
      uint32_t depth,
      PixelFormat pixel_format,
      uint32_t num_samples,
      ImageUsageBits usage_bits,
      TextureSamplerState sampler_state = TextureSamplerState());
  ~VulkanTexture2dArray() override;
  VulkanTexture2dArray() = delete;

  ResourceHandle getResourceHandle() const final {
    return reinterpret_cast<ResourceHandle>(vk_image_);
  }
  VkImage getImage() const { return vk_image_; }
  VkImageView getImageView() const { return vk_image_view_; }
  VkSampler getSampler() const { return vk_sampler_; }

  uint32_t getWidth() const { return width_; }
  uint32_t getHeight() const { return height_; }
  uint32_t getDepth() const { return depth_; }
  PixelFormat getPixelFormat() const { return pixel_format_; }
  uint32_t getNumSamples() const { return num_samples_; }

  void resize(const uint32_t depth) final;
  void resize(const uint32_t width, const uint32_t height) final;
  void resize(const uint32_t width, const uint32_t height, const uint32_t depth) final;

  void clear(const PixelFormat pixelFormat, const void* pixelData = nullptr) final;

  // set arrayIdx to -1 to clear the subregion in all array textures
  void clearRegion(const int32_t index,
                   const uint32_t start_x,
                   const uint32_t start_y,
                   const uint32_t width,
                   const uint32_t height,
                   const PixelFormat pixel_format,
                   const void* pixel_data = nullptr) final;

  void setPixels(const uint32_t width,
                 const uint32_t height,
                 const uint32_t depth,
                 const PixelFormat pixel_format,
                 const void* pixel_data,
                 const uint32_t start_x = 0,
                 const uint32_t start_y = 0,
                 const uint32_t start_z = 0) final;

  void setPixelsAtIndex(const int32_t index,
                        const uint32_t width,
                        const uint32_t height,
                        const PixelFormat pixel_format,
                        const void* pixel_data,
                        const uint32_t start_x = 0,
                        const uint32_t start_y = 0) override;

  void getPixels(const PixelFormat pixel_format,
                 void* pixel_data,
                 const uint64_t buffer_size) override;

 private:
  void initResource() override;
  void cleanupResourceBase() final;
  void validateTexture(Texture2d* texture);
  void makeEmpty() final;
  void rebuild(uint32_t width, uint32_t height, uint32_t depth);

  VkImage vk_image_;
  VkImageView vk_image_view_;
  VkSampler vk_sampler_;
  VkImageUsageFlagBits vk_usage_bits_;

  VkDeviceMemory vk_device_memory_;
  VkMemoryRequirements vk_memory_requirements_;
};

}  // namespace gfx
