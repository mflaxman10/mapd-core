#include "GfxDriver/Drivers/Vulkan/Commands/VulkanCommandBuffers.h"

#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"

namespace gfx {

//
// Command Buffer
//
VulkanCommandBuffer::VulkanCommandBuffer(VulkanDeviceContext& device_ctx,
                                         VulkanCommandPool& owning_pool,
                                         VulkanQueue* submit_queue,
                                         VkCommandBuffer handle,
                                         uint32_t index)
    : device_ctx_{device_ctx}
    , owning_pool_{owning_pool}
    , submit_queue_{submit_queue}
    , vk_command_buffer_{handle}
    , index_{index}
    , state_{State::kInitial}
    , fence_{device_ctx.getFenceManager().acquireFence()} {
  CHECK(submit_queue);
}

VulkanCommandBuffer::~VulkanCommandBuffer() {
  if (state_ == State::kPending) {
    // Give buffer an opportunity to complete in case it's still
    // really valid
    waitForCompletion(100);
  }
  if (fence_) {
    device_ctx_.getFenceManager().releaseFence(fence_);
  }
}

void VulkanCommandBuffer::beginRecording() {
  CHECK(state_ == State::kInitial);

  VkCommandBufferBeginInfo begin_info = {};
  begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;

  // We do not support resubmitting a command buffer, we always reset
  // and re-record them
  begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

  // No secondary command buffers yet, so pInheritanceInfo not used
  begin_info.pInheritanceInfo = nullptr;

  CHECK_VKRESULT(vkBeginCommandBuffer(vk_command_buffer_, &begin_info),
                 "beginning command buffer recording");
  state_ = State::kRecording;
}

void VulkanCommandBuffer::endRecordingAndSubmit() {
  CHECK(state_ == State::kRecording);
  // Finish recording command buffer and check for errors
  CHECK_VKRESULT(vkEndCommandBuffer(vk_command_buffer_),
                 "ending command buffer recording");
  state_ = State::kExecutable;

  VkSubmitInfo submit_info = {};
  submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
  submit_info.commandBufferCount = 1;
  submit_info.pCommandBuffers = &vk_command_buffer_;

  auto vk_fence = fence_->getHandle();
  submit_queue_->submit(1, &submit_info, vk_fence);

  state_ = State::kPending;
}

bool VulkanCommandBuffer::waitForCompletion(uint64_t timeout_in_ms) {
  if (fence_->wait(timeout_in_ms) == Fence::Status::kSignaled) {
    owning_pool_.releaseCommandBuffer(this);
    return true;
  } else {
    return false;
  }
}

VkResult VulkanCommandBuffer::reset() {
  auto result = vkResetCommandBuffer(vk_command_buffer_,
                                     VK_COMMAND_BUFFER_RESET_RELEASE_RESOURCES_BIT);
  if (result == VK_SUCCESS) {
    state_ = VulkanCommandBuffer::State::kInitial;
    fence_->reset();
  }
  return result;
}

void VulkanCommandBuffer::setSubmitQueue(VulkanQueue* queue) {
  CHECK(queue);
  submit_queue_ = queue;
}

void VulkanCommandBuffer::beginRenderPass(VkRenderPassBeginInfo* begin_info,
                                          VkSubpassContents subpass_contents) {
  CHECK(state_ == State::kRecording);
  vkCmdBeginRenderPass(vk_command_buffer_, begin_info, subpass_contents);
  state_ = VulkanCommandBuffer::State::kInRenderpass;
}

void VulkanCommandBuffer::endRenderPass() {
  CHECK(state_ == State::kInRenderpass);
  vkCmdEndRenderPass(vk_command_buffer_);
  state_ = VulkanCommandBuffer::State::kRecording;
}

//
// Memory Barriers
//

std::tuple<VkAccessFlags, VkImageLayout> access_mask_and_image_layout(
    const ImageLayout texture_image_layout) {
  VkAccessFlags access_mask{0};
  VkImageLayout image_layout{VK_IMAGE_LAYOUT_UNDEFINED};
  switch (texture_image_layout) {
    case ImageLayout::kUndefined:
      access_mask = 0;
      image_layout = VK_IMAGE_LAYOUT_UNDEFINED;
      break;
    case ImageLayout::kAttachment:
      access_mask =
          VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT;
      image_layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
      break;
    case ImageLayout::kShaderReadOnly:
      access_mask = VK_ACCESS_SHADER_READ_BIT;
      image_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
      break;
    case ImageLayout::kTransferSrc:
      access_mask = VK_ACCESS_TRANSFER_READ_BIT;
      image_layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
      break;
    case ImageLayout::kTransferDst:
      access_mask = VK_ACCESS_TRANSFER_WRITE_BIT;
      image_layout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
      break;
    case ImageLayout::kMapRead:
      access_mask = VK_ACCESS_MEMORY_READ_BIT;
      image_layout = VK_IMAGE_LAYOUT_GENERAL;
      break;
    case ImageLayout::kMapWrite:
      access_mask = VK_ACCESS_MEMORY_WRITE_BIT;
      image_layout = VK_IMAGE_LAYOUT_GENERAL;
      break;
  }
  return {access_mask, image_layout};
}

void VulkanCommandBuffer::insertImageLayoutTransition(
    VkImage image,
    ImageLayout in_layout,
    ImageLayout out_layout,
    VkPipelineStageFlags in_stage_mask,
    VkPipelineStageFlags out_stage_mask,
    VkImageSubresourceRange subresource_range) {
  auto [in_access_mask, in_vk_layout] = access_mask_and_image_layout(in_layout);
  auto [out_access_mask, out_vk_layout] = access_mask_and_image_layout(out_layout);

  VkImageMemoryBarrier barrier = {};
  barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
  barrier.srcAccessMask = in_access_mask;
  barrier.dstAccessMask = out_access_mask;
  barrier.oldLayout = in_vk_layout;
  barrier.newLayout = out_vk_layout;
  barrier.image = image;
  barrier.subresourceRange = subresource_range;

  vkCmdPipelineBarrier(vk_command_buffer_,
                       in_stage_mask,
                       out_stage_mask,
                       0,
                       0,
                       nullptr,
                       0,
                       nullptr,
                       1,
                       &barrier);
}

//
// Command Pool
//
VulkanCommandPool::VulkanCommandPool(VulkanDeviceContext& device_context)
    : device_ctx_{device_context}, vk_command_pool_{VK_NULL_HANDLE} {}

void VulkanCommandPool::createPool(uint32_t queue_family) {
  // TODO: finish support for multiple command pools
  VkCommandPoolCreateInfo pool_info = {};
  pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
  pool_info.queueFamilyIndex = queue_family;
  pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;

  VkResult result = vkCreateCommandPool(
      device_ctx_.getHandle(), &pool_info, nullptr, &vk_command_pool_);
  CHECK_VKRESULT(result, "creating CommandPool");
}

VulkanCommandBuffer* VulkanCommandPool::acquireCommandBuffer(VulkanQueue& submit_queue) {
  if (free_cmd_buffers_.size()) {
    auto* cmd_buffer = command_buffers_[free_cmd_buffers_.back()].get();
    free_cmd_buffers_.pop_back();
    cmd_buffer->setSubmitQueue(&submit_queue);
    return cmd_buffer;
  } else {
    return addCommandBuffer(submit_queue);
  }
}

void VulkanCommandPool::releaseCommandBuffer(VulkanCommandBuffer* cmd_buffer) {
  CHECK(cmd_buffer);
  CHECK_EQ(&cmd_buffer->getOwningPool(), this);
  auto result = cmd_buffer->reset();
  if (result != VK_SUCCESS) {
    // TODO(scb): Clean up after this failure case. Destroy buffer? Pool?
    CHECK_VKRESULT(result, "resetting command buffer");
  } else {
    free_cmd_buffers_.push_back(cmd_buffer->index_);
  }
}

void VulkanCommandPool::resetPool() {
  command_buffers_.resize(0);
  auto result = vkResetCommandPool(device_ctx_.getHandle(),
                                   vk_command_pool_,
                                   VK_COMMAND_POOL_RESET_RELEASE_RESOURCES_BIT);
  if (result != VK_SUCCESS) {
    // TODO
    CHECK_VKRESULT(result, "resetting command pool");
  }
}

void VulkanCommandPool::destroyPool() {
  command_buffers_.resize(0);
  if (vk_command_pool_ != VK_NULL_HANDLE) {
    vkDestroyCommandPool(device_ctx_.getHandle(), vk_command_pool_, nullptr);
    vk_command_pool_ = VK_NULL_HANDLE;
  }
}

VulkanCommandBuffer* VulkanCommandPool::addCommandBuffer(VulkanQueue& submit_queue) {
  VkCommandBufferAllocateInfo alloc_info = {};
  alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
  alloc_info.commandPool = vk_command_pool_;
  alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
  alloc_info.commandBufferCount = 1;

  VkCommandBuffer buffer_handle;
  CHECK_VKRESULT(
      vkAllocateCommandBuffers(device_ctx_.getHandle(), &alloc_info, &buffer_handle),
      "allocating command buffers");
  uint32_t index = command_buffers_.size();
  command_buffers_.emplace_back(std::make_unique<VulkanCommandBuffer>(
      device_ctx_, *this, &submit_queue, buffer_handle, index));
  return command_buffers_.back().get();
}

}  // namespace gfx
