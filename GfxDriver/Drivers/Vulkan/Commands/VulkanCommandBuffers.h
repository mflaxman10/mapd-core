#pragma once

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/Drivers/Vulkan/Commands/FenceManager.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanQueue.h"

namespace gfx {

class VulkanCommandPool;

//
// VulkanCommandBuffer
//
class VulkanCommandBuffer : boost::noncopyable {
 public:
  enum State { kInitial, kRecording, kInRenderpass, kExecutable, kPending, kInvalid };

  explicit VulkanCommandBuffer(VulkanDeviceContext& device_ctx,
                               VulkanCommandPool* owning_pool,
                               VkCommandBuffer handle,
                               uint32_t index);
  VulkanCommandBuffer() = delete;
  ~VulkanCommandBuffer();

  void beginRecording();
  void endRecordingAndSubmit(VulkanQueue& queue);

  // returns true if fence was signaled, false if timed out
  bool waitForCompletion(uint64_t timeout_in_ms);

  void beginRenderPass(VkRenderPassBeginInfo* begin_info,
                       VkSubpassContents subpass_contents);
  void endRenderPass();

  State getState() const { return state_; }

  VkCommandBuffer getHandle() const { return vk_command_buffer_; }
  const VulkanCommandPool* getOwningPool() const { return owning_pool_; }

 private:
  VulkanDeviceContext& device_ctx_;
  VulkanCommandPool* owning_pool_;
  VkCommandBuffer vk_command_buffer_;
  uint32_t index_;
  State state_;
  Fence* fence_;

  VkResult reset();

  friend class VulkanCommandPool;
};

//
// VulkanCommandPool
//
class VulkanCommandPool : boost::noncopyable {
  friend class CommandBufferMgr;

 public:
  explicit VulkanCommandPool(VulkanDeviceContext& device_context);
  VulkanCommandPool() = delete;

  ~VulkanCommandPool() = default;

  void createPool(uint32_t queue_family);

  // Destroying or resetting the pool automatically destroys all command buffers
  void destroyPool();
  void resetPool();

  VulkanCommandBuffer* acquireCommandBuffer();
  void releaseCommandBuffer(VulkanCommandBuffer* cmd_buffer);

  VkCommandPool getHandle() const { return vk_command_pool_; }

 private:
  VulkanDeviceContext& device_ctx_;
  VkCommandPool vk_command_pool_;
  std::vector<std::unique_ptr<VulkanCommandBuffer>> command_buffers_;
  std::vector<uint32_t> free_cmd_buffers_;

  VulkanCommandBuffer* addCommandBuffer();
};

}  // namespace gfx
