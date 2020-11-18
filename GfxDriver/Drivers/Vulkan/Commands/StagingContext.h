#pragma once

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/Drivers/Vulkan/Commands/VulkanCommandBuffers.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanBaseBuffer.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2d.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2dArray.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Resources/ResourcePtr.h"
#include "GfxDriver/Resources/Types.h"

namespace gfx {

class StagingContext : boost::noncopyable {
 public:
  explicit StagingContext(VulkanDeviceContext& device_context);
  StagingContext() = delete;
  ~StagingContext();

  void getPixels(const VulkanTexture2d& texture,
                 const uint32_t width,
                 const uint32_t height,
                 const PixelFormat pixel_format,
                 const std::optional<ImageLayout> in_layout,
                 const std::optional<ImageLayout> out_layout,
                 std::byte* pixel_data,
                 const uint64_t pixel_data_size,
                 const bool invert_y);
  void getPixels(const VulkanTexture2dArray& texture,
                 const uint32_t width,
                 const uint32_t height,
                 const uint32_t depth,
                 const PixelFormat pixel_format,
                 const std::optional<ImageLayout> in_layout,
                 const std::optional<ImageLayout> out_layout,
                 std::byte* pixel_data,
                 const uint64_t pixel_data_size,
                 const bool invert_y);

  void copyOrResolvePixels(const VulkanTexture2d& src_texture,
                           const VulkanTexture2d& dst_texture,
                           const uint32_t width,
                           const uint32_t height,
                           const PixelFormat pixel_format);

  void copyTextureToPixelBufferStart(const VulkanTexture2d& texture,
                                     PixelBuffer2d& pbo,
                                     const uint32_t width,
                                     const uint32_t height);

  void copyTextureToPixelBufferFinish(PixelBuffer2d& pbo);

  // Get a host visible staging buffer that can be mapped
  Buffer* acquireStagingBuffer(uint64_t size);

  // Release the staging buffer, automatically copying the data to
  // the destination buffer/image, which must be device local
  // pass nullptr to skip copy
  void releaseStagingBuffer(Buffer* dest_buffer);
  void releaseStagingBuffer(Texture2d* dest_texture,
                            const std::optional<ImageLayout> out_layout);
  void releaseStagingBuffer(Texture2dArray* dest_texture_array,
                            const std::optional<ImageLayout> out_layout);

 private:
  VulkanDeviceContext& device_context_;
  std::unique_ptr<VulkanCommandPool> graphics_command_pool_;
  std::unique_ptr<VulkanCommandPool> transfer_command_pool_;
  VulkanQueue* graphics_queue_;
  VulkanQueue* transfer_queue_;
  resource_ptr<Buffer> staging_buffer_;

  enum class SubmitQueue { kGraphics, kTransfer };

  VulkanCommandBuffer* beginCommandRecording(SubmitQueue submit_queue);
  void submitCommandSequence(VulkanCommandBuffer* cmd_buffer,
                             SubmitQueue submit_queue,
                             const uint64_t timeout_in_ms = 0ULL);
  void waitForCommandSequence(VulkanCommandBuffer* cmd_buffer,
                              const uint64_t timeout_in_ms);

  // Caller must perform range checking to ensure source and dest can accomodate size
  void copyBuffer(VkBuffer source, VkBuffer dest, VkDeviceSize size);

  void getPixels(VkImage src_image,
                 const uint32_t width,
                 const uint32_t height,
                 const uint32_t layer_count,
                 const PixelFormat pixel_format,
                 const std::optional<ImageLayout> in_layout,
                 const std::optional<ImageLayout> out_layout,
                 std::byte* pixel_data,
                 const uint64_t pixel_data_size,
                 const bool invert_y);

  void releaseStagingBuffer(VkImage image,
                            const uint32_t width,
                            const uint32_t height,
                            const uint32_t layer_count,
                            const std::optional<ImageLayout> out_layout);

  void insertImageMemoryBarrier(VkCommandBuffer cmd_buffer,
                                SubmitQueue submit_queue,
                                VkImage image,
                                VkAccessFlags src_access_mask,
                                VkAccessFlags dst_access_mask,
                                VkImageLayout old_image_layout,
                                VkImageLayout new_image_layout,
                                VkPipelineStageFlags src_stage_mask,
                                VkPipelineStageFlags dst_stage_mask,
                                VkImageSubresourceRange subresource_range);
};

}  // namespace gfx
