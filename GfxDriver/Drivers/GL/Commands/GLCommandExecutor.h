#pragma once

#include "GfxDriver/Commands/CommandExecutor.h"

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Resources/GLRenderPass.h"
#include "GfxDriver/Resources/Framebuffer.h"

namespace gfx {
namespace GL {

class GLCommandExecutor : public CommandExecutor {
 public:
  explicit GLCommandExecutor(const DeviceContext& device_context);
  GLCommandExecutor() = delete;
  ~GLCommandExecutor() final = default;

  const DeviceContext& getDeviceContext() const override;

  void resetState(bool abort_on_exception) final;

  // Persistent render area used for setting RenderPass render areas
  void setDefaultViewportAndRenderArea(uint32_t x,
                                       uint32_t y,
                                       uint32_t width,
                                       uint32_t height) override;
  void setRenderArea(uint32_t x, uint32_t y, uint32_t width, uint32_t height) override;

  // Command sequence
  void beginCommandSequence() final {}
  void submitCommandSequence(const std::string_view name,
                             CommandList::SubmitType submit_type,
                             const std::vector<SemaphoreHandle>& wait_semaphores,
                             const std::vector<SemaphoreHandle>& signal_semaphores) final;
  void submitCommandBatch() final;
  void waitForCompletion(bool is_profiling_run) final;

  // Commands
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
                           const IndirectDrawIndexBuffer& indirect_buffer,
                           uint32_t draw_count,
                           uint32_t first_index) final;

  void drawIndexed(Pipeline& pipeline,
                   const VertexBuffer& vertex_buffer,
                   const IndexBuffer& index_buffer,
                   uint32_t index_count,
                   uint32_t first_index,
                   uint32_t instance_count,
                   uint32_t first_instance) final;

  void drawIndexed(Pipeline& pipeline,
                   const VertexBufferRefs& vertex_buffer_refs,
                   const IndexBuffer& index_buffer,
                   uint32_t index_count,
                   uint32_t first_index,
                   uint32_t instance_count,
                   uint32_t first_instance) final;

  void drawMeshTasksNV(Pipeline& pipeline,
                       uint32_t task_count,
                       uint32_t first_task) final;

  void fillBuffer(const Buffer& buffer,
                  uint32_t data,
                  uint64_t num_bytes,
                  uint64_t offset) final;

  void copyBuffer(const Buffer& src_buffer,
                  const Buffer& dst_buffer,
                  uint64_t num_bytes,
                  uint64_t src_offset,
                  uint64_t dst_offset) final;

  void transitionFramebufferLayout(Framebuffer& framebuffer, ImageLayout layout) final {}
  void clearFramebufferAttachment(Framebuffer& framebuffer,
                                  Framebuffer::Attachment attachment) final;

  void clearTexture(Texture& texture, ImageLayout final_layout) final;

  void imageMemoryBarrier(Texture& texture,
                          ImageMemoryBarrierType barrier_type,
                          std::optional<ImageLayout> to_layout) override;

  void bufferMemoryBarrier(const Buffer&, BufferMemoryBarrierType barrier_type) final {}

  void setPushConstantUInt32(Pipeline& pipeline,
                             std::string_view name,
                             ShaderStageBits shader_stages,
                             uint32_t value,
                             uint32_t) final;

  void dispatchCompute(Pipeline& pipeline_,
                       uint32_t specialization_id,
                       uint32_t group_count_x,
                       uint32_t group_count_y,
                       uint32_t group_count_z) final;

  void insertLabel(const std::string_view name) final {}
  void pushLabel(const std::string_view name) final {}
  void popLabel() final {}

 private:
  OpenGLContext& gl_context_;

  Pipeline* bound_pipeline_;

  const Framebuffer* restore_framebuffer_;
  Framebuffer::AttachmentVector restore_attachments_;

  // renderpass tracking
  GLRenderPass* render_pass_;
  Framebuffer* framebuffer_;
  uint32_t subpass_index_;

  gl::GLenum bindPipelineAndGetPrimitiveMode(Pipeline& pipeline);
  void imageMemoryBarrier(ImageMemoryBarrierType barrier_type);
};

using GLCommandExecutorUqPtr = std::unique_ptr<GLCommandExecutor>;

}  // namespace GL
}  // namespace gfx
