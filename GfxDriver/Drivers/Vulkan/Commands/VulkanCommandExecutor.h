#pragma once

#include "GfxDriver/Commands/CommandExecutor.h"

#include <memory>
#include <vector>

#include <vulkan/vulkan.h>

#include "GfxDriver/Drivers/Vulkan/Commands/VulkanCommandBuffers.h"
#include "GfxDriver/Drivers/Vulkan/Resources/ImageLayoutManager.h"
#include "GfxDriver/Drivers/Vulkan/Resources/VulkanRenderPass.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "GfxDriver/Resources/Pipeline.h"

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
  void submitCommandSequence(CommandList::SubmitType submit_type) final;
  void waitForCompletion(bool is_profiling_run) final;

  // Command pool
  void resetCommandPool() final;

  VulkanCommandPool& getCommandPool() { return *command_pool_; }

  //
  // Commands
  //
  void beginRenderPass(RenderPass& render_pass, Framebuffer& framebuffer) final;
  void endRenderPass() final;
  void nextSubpass() final;

  void setViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height) final;

  void drawFullScreenQuad(Pipeline& pipeline) final;

  void drawVertices(Pipeline& pipeline,
                    const VertexBuffer& vertex_buffer,
                    uint32_t vertex_count,
                    uint64_t offset_bytes,
                    uint32_t first_vertex,
                    uint32_t instance_count,
                    uint32_t start_instance) final;

  void drawVertices(Pipeline& pipeline,
                    const VertexBufferRefs& vertex_buffer_refs,
                    uint32_t vertex_count,
                    uint32_t first_vertex,
                    uint32_t instance_count,
                    uint32_t start_instance) final;

  void drawIndirect(Pipeline& pipeline,
                    const VertexBuffer& vertex_buffer,
                    const IndirectDrawVertexBuffer& indirect_buffer,
                    uint32_t draw_count,
                    uint32_t first_index) final;

  void drawIndirectIndexed(Pipeline& pipeline,
                           const VertexBuffer& vertex_buffer,
                           const IndexBuffer& index_buffer,
                           const IndirectDrawIndexBuffer& buffer,
                           uint32_t draw_count,
                           uint32_t first_index) final;

  void drawIndexed(Pipeline& pipeline,
                   const VertexBuffer& vertex_buffer,
                   const IndexBuffer& index_buffer,
                   uint32_t index_count,
                   uint32_t start_index,
                   uint32_t instance_count,
                   uint32_t start_instance) final;

  void drawIndexed(Pipeline& pipeline,
                   const VertexBufferRefs& vertex_buffer_refs,
                   const IndexBuffer& index_buffer,
                   uint32_t index_count,
                   uint32_t start_index,
                   uint32_t instance_count,
                   uint32_t start_instance) final;

  void drawMeshTasksNV(Pipeline& pipeline,
                       uint32_t task_count,
                       uint32_t first_task) final;

  void transitionFramebufferLayout(Framebuffer& framebuffer, ImageLayout layout) final;
  void clearFramebufferAttachment(Framebuffer& framebuffer,
                                  Framebuffer::Attachment attachment) final;

  void clearPixels(Texture2d& texture) final;
  void clearPixels(Texture2dArray& texture_array) final;

  void imageMemoryBarrier(Texture2d& texture,
                          ImageMemoryBarrierType barrier_type,
                          std::optional<ImageLayout> to_layout) final;
  void imageMemoryBarrier(Texture2dArray& texture_array,
                          ImageMemoryBarrierType barrier_type,
                          std::optional<ImageLayout> to_layout) final;

  void setPushConstantUInt32(Pipeline& pipeline,
                             std::string_view name,
                             ShaderStage shader_stage,
                             uint32_t value) final;

  void setIntUniformAttribute(Material& material, std::string_view name, int value) final;

  void dispatchCompute(Pipeline& pipeline,
                       uint32_t group_count_x,
                       uint32_t group_count_y,
                       uint32_t group_count_z) final;

 private:
  VulkanDeviceContext& device_context_;
  VulkanQueue& queue_;
  const VulkanDeviceFunctions& device_funcs_;
  std::unique_ptr<VulkanCommandPool> command_pool_;
  ImageLayoutManager& image_layout_mgr_;

  VulkanCommandBuffer* active_buffer_;

  VkRect2D render_area_;
  VkRect2D viewport_;
  VulkanRenderPass* current_render_pass_;
  uint32_t subpass_index_;

  // Pipeline and buffer bindings for active_buffer_
  VkPipeline bound_graphics_pipeline_;
  VkPipeline bound_compute_pipeline_;
  std::array<VkBuffer, 2> bound_vertex_buffers_;
  VkBuffer bound_index_buffer_;

  void bindPipeline(const VkCommandBuffer vk_cmd_buffer,
                    const Pipeline::Type type,
                    const Pipeline& pipeline);
  void bindVertexBuffer(const VkCommandBuffer vk_cmd_buffer,
                        const VertexBuffer& vertex_buffer,
                        const uint32_t binding,
                        const uint64_t offset_bytes);
  void bindIndexBuffer(const VkCommandBuffer vk_cmd_buffer,
                       const IndexBuffer& index_buffer);
  inline void clearBindings() {
    bound_graphics_pipeline_ = VK_NULL_HANDLE;
    bound_compute_pipeline_ = VK_NULL_HANDLE;
    bound_vertex_buffers_ = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    bound_index_buffer_ = VK_NULL_HANDLE;
    current_render_pass_ = nullptr;
    active_buffer_ = nullptr;
  }

  void clearImage(const VkCommandBuffer vk_cmd_buffer,
                  const VkImage vk_image,
                  const VkImageAspectFlags vk_image_aspect,
                  const uint32_t layer_count,
                  ImageLayout final_layout_if_undefined);

  void imageMemoryBarrier(const VkImage vk_image,
                          const PixelFormat pixel_format,
                          const uint32_t layer_count,
                          ImageMemoryBarrierType barrier_type,
                          std::optional<ImageLayout> to_layout);
};

}  // namespace gfx
