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

  explicit VulkanCommandBuffer(const VulkanDeviceContext& device_ctx,
                               VulkanCommandPool& owning_pool,
                               VkCommandBuffer handle,
                               uint32_t index);
  VulkanCommandBuffer() = delete;
  ~VulkanCommandBuffer();

  // RenderPasses
  void beginRenderPass(VkRenderPassBeginInfo* begin_info,
                       VkSubpassContents subpass_contents);
  void endRenderPass();

  // Internal state
  const State getState() const { return state_; }
  const VkCommandBuffer getHandle() const { return vk_command_buffer_; }
  const VulkanCommandPool& getOwningPool() const { return owning_pool_; }
  const VulkanQueue& getSubmitQueue() const { return *submit_queue_; }

 private:
  const VulkanDeviceContext& device_ctx_;
  VulkanCommandPool& owning_pool_;
  VulkanQueue* submit_queue_;
  VkCommandBuffer vk_command_buffer_;
  uint32_t index_;
  State state_;
  Fence* fence_;

  VkResult reset();
  void setSubmitQueue(VulkanQueue* submit_queue);

  void beginRecording();
  void endRecordingAndSubmit();
  void endRecordingAndSubmit(const std::vector<VkSemaphore>& wait_semaphores,
                             const std::vector<VkPipelineStageFlags>& wait_stage_flags,
                             const std::vector<VkSemaphore>& signal_semaphores);

  State refreshFenceState();
  void waitForCompletion(uint64_t timeout_in_ms);

  friend class VulkanCommandPool;
};

//
// VulkanCommandPool
//
class VulkanCommandPool : boost::noncopyable {
 public:
  explicit VulkanCommandPool(const VulkanDeviceContext& device_context);
  VulkanCommandPool() = delete;
  ~VulkanCommandPool() = default;

  void createPool(uint32_t queue_family);

  // Destroying the pool automatically destroys all command buffers
  void destroyPool();

  // resetPool:
  // resets all buffers to kInitial, resets the pool itself, clearing storage on the
  // device, and resets pending and free lists. This must be called regularly to prevent
  // gpu memory accumulation. It is very cheap.
  void resetPool();

  // Acquire a command buffer for recording, either from the free list or
  // by allocating a new buffer
  // submit_queue family index must match the one used by createPool (e.g. graphics)
  // returned command buffer is set to kRecording state
  VulkanCommandBuffer* acquireBuffer(VulkanQueue& submit_queue);

  // Submit buffer to the queue specified by acquireBuffer. This will set the state to
  // kPending, making the buffer unusable until it completes and is reset
  void submitBuffer(VulkanCommandBuffer* cmd_buffer);

  // Submit buffer including optional vectors of wait and signal semaphores
  // Pass empty vectors if wait and/or signal aren't needed
  // Commands will hold until all wait semaphores are completed before execution starts
  // All signal semaphores will be set to the signalled state after commands complete
  void submitBuffer(VulkanCommandBuffer* cmd_buffer,
                    const std::vector<VkSemaphore>& wait_semaphores,
                    const std::vector<VkPipelineStageFlags>& wait_stages,
                    const std::vector<VkSemaphore>& signal_semaphores);

  // Wait for any pending buffers for timeout milliseconds
  // Returns true if all pending buffers completed
  bool waitForPendingBuffers(uint64_t timeout_in_ms);

  VkCommandPool getHandle() const { return vk_command_pool_; }

 private:
  const VulkanDeviceContext& device_ctx_;
  VkCommandPool vk_command_pool_;
  uint32_t queue_family_index_;

  std::vector<std::unique_ptr<VulkanCommandBuffer>> command_buffers_;
  std::vector<uint32_t> pending_buffer_ids_;
  std::vector<uint32_t> free_buffer_ids_;

  VulkanCommandBuffer* addBuffer();
  void refreshFencesAndBufferIds();
};

}  // namespace gfx
