#pragma once

#include "GfxDriver/Commands/CommandExecutor.h"

#include <memory>
#include <vector>

#include <vulkan/vulkan.h>

#include "GfxDriver/Drivers/Vulkan/Commands/VulkanCommandBuffers.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"

namespace gfx {

class VulkanCommandExecutor : public CommandExecutor {
 public:
  explicit VulkanCommandExecutor(VulkanDeviceContext& device, VulkanQueue& queue);
  ~VulkanCommandExecutor();

  const DeviceContext& getDeviceContext() const final;

  // Attempt to clean up internal state. Should generally only be called
  // in exceptional cases, such as when an error occurs mid execution
  void resetState(bool abort_on_exception) final;

  // Persistent render area used for setting RenderPass render regions
  // in Vulkan and Viewports in both OpenGL and Vulkan
  void setRenderArea(uint32_t x, uint32_t y, uint32_t width, uint32_t height) final;

  // Command sequence
  void beginCommandSequence() final;
  void submitCommandSequence(bool wait_until_complete) final;
  void waitForCompletion() final {}

  //
  // Commands
  //
  void beginRenderPass(RenderPass& render_pass,
                       Framebuffer& framebuffer,
                       bool clear_to_zero) final;
  void endRenderPass() final;
  void nextSubpass() final;

  void setViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height) final;
  void drawFullScreenQuad(Pipeline& pipeline) final;
  void drawVertices(Pipeline& pipeline,
                    BufferWrapper& buffer,
                    uint32_t start_index,
                    uint32_t count) final;

 private:
  VulkanDeviceContext& device_context_;
  VulkanQueue& queue_;
  std::unique_ptr<VulkanCommandPool> command_pool_;

  VulkanCommandBuffer* active_buffer_;

  // renderpass tracking
  VkRect2D render_area_;
  RenderPass* render_pass_;
  Framebuffer* framebuffer_;
  uint32_t subpass_index_;
};

}  // namespace gfx
