#pragma once

#include <vulkan/vulkan.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/Drivers/Vulkan/Commands/FenceManager.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanQueue.h"
#include "GfxDriver/Resources/Enums.h"

namespace gfx {

class VulkanCommandPool;

//
// VulkanCommandBuffer
//
class VulkanCommandBuffer : boost::noncopyable {
 public:
  enum State { kInitial, kRecording, kInRenderpass, kExecutable, kPending, kInvalid };

  explicit VulkanCommandBuffer(VulkanDeviceContext& device_ctx,
                               VulkanCommandPool& owning_pool,
                               VulkanQueue* submit_queue,
                               VkCommandBuffer handle,
                               uint32_t index);
  VulkanCommandBuffer() = delete;
  ~VulkanCommandBuffer();

  void beginRecording();
  void endRecordingAndSubmit();

  // returns true if fence was signaled, false if timed out
  bool waitForCompletion(uint64_t timeout_in_ms);

  // RenderPasses
  void beginRenderPass(VkRenderPassBeginInfo* begin_info,
                       VkSubpassContents subpass_contents);
  void endRenderPass();

  // Memory barriers
  void insertImageLayoutTransition(VkImage image,
                                   ImageLayout in_layout,
                                   ImageLayout out_layout,
                                   VkPipelineStageFlags in_stage_mask,
                                   VkPipelineStageFlags out_stage_mask,
                                   VkImageSubresourceRange subresource_range);

  // Internal state
  State getState() const { return state_; }
  VkCommandBuffer getHandle() const { return vk_command_buffer_; }
  VulkanCommandPool& getOwningPool() const { return owning_pool_; }
  const VulkanQueue& getSubmitQueue() const { return *submit_queue_; }

 private:
  VulkanDeviceContext& device_ctx_;
  VulkanCommandPool& owning_pool_;
  VulkanQueue* submit_queue_;
  VkCommandBuffer vk_command_buffer_;
  uint32_t index_;
  State state_;
  Fence* fence_;

  VkResult reset();
  void setSubmitQueue(VulkanQueue* submit_queue);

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

  VulkanCommandBuffer* acquireCommandBuffer(VulkanQueue& submit_queue);
  void releaseCommandBuffer(VulkanCommandBuffer* cmd_buffer);

  VkCommandPool getHandle() const { return vk_command_pool_; }

 private:
  VulkanDeviceContext& device_ctx_;
  VkCommandPool vk_command_pool_;
  std::vector<std::unique_ptr<VulkanCommandBuffer>> command_buffers_;
  std::vector<uint32_t> free_cmd_buffers_;

  VulkanCommandBuffer* addCommandBuffer(VulkanQueue& submit_queue);
};

}  // namespace gfx
