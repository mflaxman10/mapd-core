#include "GfxDriver/Drivers/Vulkan/Commands/VulkanCommandExecutor.h"

#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanMaterial.h"
#include "GfxDriver/Drivers/Vulkan/Pipeline/VulkanPipeline.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanRenderPass.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanQueue.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "GfxDriver/Resources/BufferWrapper.h"

namespace gfx {

VulkanCommandExecutor::VulkanCommandExecutor(VulkanDeviceContext& device_context,
                                             VulkanQueue& queue)
    : device_context_{device_context}
    , queue_{queue}
    , command_pool_{std::make_unique<VulkanCommandPool>(device_context)}
    , active_buffer_{nullptr}
    , render_area_{}
    , render_pass_{nullptr}
    , framebuffer_{nullptr}
    , subpass_index_{0} {
  command_pool_->createPool(queue.getFamilyIndices());
}

VulkanCommandExecutor::~VulkanCommandExecutor() {
  if (command_pool_) {
    command_pool_->destroyPool();
    command_pool_ = nullptr;
  }
}

const DeviceContext& VulkanCommandExecutor::getDeviceContext() const {
  return device_context_;
}

void VulkanCommandExecutor::setRenderArea(uint32_t x,
                                          uint32_t y,
                                          uint32_t width,
                                          uint32_t height) {
  render_area_ = {{(int32_t)x, (int32_t)y}, {width, height}};
}

void VulkanCommandExecutor::beginCommandSequence() {
  CHECK(active_buffer_ == nullptr);
  active_buffer_ = command_pool_->acquireCommandBuffer();
  active_buffer_->beginRecording();
}

void VulkanCommandExecutor::submitCommandSequence(bool wait_until_complete) {
  CHECK(active_buffer_);
  active_buffer_->endRecordingAndSubmit(queue_);
  if (wait_until_complete) {
    // arbitrary timeout of 10 sec for a single command buffer
    if (!active_buffer_->waitForCompletion(10000)) {
      resetState(false);
      THROW_RUNTIME_EX("Command buffer failed to complete");
    }
  } else {
    // wait_until_complete is always true for the initial commit
    // TODO: pending command buffers
    LOG(FATAL) << "wait_until_complete must always be true";
  }
  active_buffer_ = nullptr;
}

void VulkanCommandExecutor::resetState(bool abort_on_exception) {
  try {
    if (active_buffer_) {
      command_pool_->releaseCommandBuffer(active_buffer_);
      active_buffer_ = nullptr;
    }
  } catch (...) {
    if (abort_on_exception) {
      LOG(FATAL)
          << "A fatal error occured attempting to reset VulkanCommandExecutor state";
    }
  }
}

void VulkanCommandExecutor::beginRenderPass(RenderPass& render_pass,
                                            Framebuffer& framebuffer,
                                            bool clear_to_zero) {
  CHECK(active_buffer_);
  CHECK(active_buffer_->getState() == VulkanCommandBuffer::State::kRecording);
  VkRenderPassBeginInfo render_pass_info = {};
  render_pass_info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
  render_pass_info.renderPass =
      reinterpret_cast<VkRenderPass>(render_pass.getResourceHandle());
  render_pass_info.framebuffer =
      reinterpret_cast<VkFramebuffer>(framebuffer.getResourceHandle());

  render_pass_info.renderArea = render_area_;

  auto* vulkan_render_pass = reinterpret_cast<VulkanRenderPass*>(&render_pass);
  auto const& clear_values = vulkan_render_pass->getClearValues();
  render_pass_info.clearValueCount = static_cast<uint32_t>(clear_values.size());
  render_pass_info.pClearValues = clear_values.data();

  active_buffer_->beginRenderPass(&render_pass_info, VK_SUBPASS_CONTENTS_INLINE);
  setViewport(0, 0, render_area_.extent.width, render_area_.extent.height);
}

void VulkanCommandExecutor::endRenderPass() {
  CHECK(active_buffer_);
  CHECK(active_buffer_->getState() == VulkanCommandBuffer::State::kInRenderpass);
  active_buffer_->endRenderPass();
}

void VulkanCommandExecutor::nextSubpass() {
  CHECK(active_buffer_->getState() == VulkanCommandBuffer::State::kInRenderpass);
  // No secondary command buffer support, so all subpasses are inline
  // VK_SUBPASS_CONTENTS_SECONDARY_COMMAND_BUFFERS support will require a new state
  // transition in VulkanCommandBuffer to restrict it to only accepting
  // VkCmdExecuteCommands until a new subpass begins or we exit the renderpass
  vkCmdNextSubpass(active_buffer_->getHandle(), VK_SUBPASS_CONTENTS_INLINE);
}

void VulkanCommandExecutor::setViewport(uint32_t x,
                                        uint32_t y,
                                        uint32_t width,
                                        uint32_t height) {
  static constexpr bool invert_viewport_y = false;
  VkViewport viewport = {};
  if constexpr (invert_viewport_y) {
    float fy = static_cast<float>(height) - static_cast<float>(y);
    viewport = {static_cast<float>(x),
                fy,
                static_cast<float>(width),
                -static_cast<float>(height),
                0.0f,
                1.0f};
  } else {
    viewport = {static_cast<float>(x),
                static_cast<float>(y),
                static_cast<float>(width),
                static_cast<float>(height),
                0.0f,
                1.0f};
  }
  vkCmdSetViewport(active_buffer_->getHandle(), 0, 1, &viewport);

  // We want Viewport and Scissor to match, so set them both at the same time
  VkRect2D scissor{static_cast<int32_t>(x), static_cast<int32_t>(y), width, height};
  vkCmdSetScissor(active_buffer_->getHandle(), 0, 1, &scissor);
}

namespace {
// command buffer must be recording, and must be inside render pass
void bind_pipeline_for_draw(const VkCommandBuffer vk_cmd_buffer,
                            const VulkanPipeline& pipeline) {
  // bind descriptor sets
  auto const* material = reinterpret_cast<const VulkanMaterial*>(pipeline.getMaterial());
  auto descriptor_set = material->getDescriptorSet();
  if (descriptor_set) {
    vkCmdBindDescriptorSets(vk_cmd_buffer,
                            VK_PIPELINE_BIND_POINT_GRAPHICS,
                            pipeline.getLayout(),
                            0,
                            1,
                            &descriptor_set,
                            0,
                            nullptr);
  }
  // bind pipeline
  vkCmdBindPipeline(vk_cmd_buffer,
                    VK_PIPELINE_BIND_POINT_GRAPHICS,
                    reinterpret_cast<VkPipeline>(pipeline.getResourceHandle()));
}
}  // namespace

void VulkanCommandExecutor::drawFullScreenQuad(Pipeline& pipeline) {
  CHECK(active_buffer_->getState() == VulkanCommandBuffer::State::kInRenderpass);
  auto vk_cmd_buffer = active_buffer_->getHandle();

  auto const* vulkan_pipeline = reinterpret_cast<const VulkanPipeline*>(&pipeline);
  bind_pipeline_for_draw(vk_cmd_buffer, *vulkan_pipeline);

  // draw
  vkCmdDraw(vk_cmd_buffer, 3, 1, 0, 0);
}

void VulkanCommandExecutor::drawVertices(Pipeline& pipeline,
                                         BufferWrapper& buffer,
                                         uint32_t start_index,
                                         uint32_t count) {
  CHECK(active_buffer_->getState() == VulkanCommandBuffer::State::kInRenderpass);
  auto vk_cmd_buffer = active_buffer_->getHandle();

  // bind descriptor sets
  auto const* vulkan_pipeline = reinterpret_cast<const VulkanPipeline*>(&pipeline);
  bind_pipeline_for_draw(vk_cmd_buffer, *vulkan_pipeline);

  // bind vertex buffer
  auto handle = reinterpret_cast<VkBuffer>(buffer.getResourceHandle());
  VkDeviceSize offset{0u};
  vkCmdBindVertexBuffers(vk_cmd_buffer, 0, 1, &handle, &offset);

  // draw
  vkCmdDraw(vk_cmd_buffer, count, 1, start_index, 0);
}

}  // namespace gfx
