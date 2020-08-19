#pragma once

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/Drivers/Vulkan/Commands/VulkanCommandBuffers.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanBaseBuffer.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanTexture2d.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Resources/ResourcePtr.h"
#include "GfxDriver/Resources/Types.h"

namespace gfx {

class StagingContext : boost::noncopyable {
 public:
  explicit StagingContext(VulkanDeviceContext& device_context);
  StagingContext() = delete;
  ~StagingContext();

  // src_texture's VkImage must be in COLOR_ATTACHMENT_OPTIMAL layout
  void getPixelsFromTexture2d(const VulkanTexture2d& src_texture,
                              std::byte* pixels,
                              bool invert_y);

  // Get a host visible staging buffer that can be mapped
  Buffer* acquireStagingBuffer(uint64_t size);

  // Release the staging buffer, automatically copying the data to dest_buffer
  // dest_buffer must be device local
  // pass nullptr for dest_buffer to skip copy
  void releaseStagingBuffer(Buffer* dest_buffer);

  // Release the staging buffer, automatically copying the data to dest_texture
  // dest_texture must be device local
  // pass nullptr for dest_texture to skip copy
  void releaseStagingBuffer(Texture2d* dest_texture);

 private:
  VulkanDeviceContext& device_context_;
  std::unique_ptr<VulkanCommandPool> command_pool_;
  resource_ptr<Buffer> staging_buffer_;

  VulkanCommandBuffer* beginCommandRecording();
  void submitCommandSequence(VulkanCommandBuffer* cmd_buffer, uint64_t timeout_in_ms);

  // Caller must perform range checking to ensure source and dest can accomodate size
  void copyBuffer(VkBuffer source, VkBuffer dest, VkDeviceSize size);
};

}  // namespace gfx
