#include "GfxDriver/Drivers/GL/Commands/GLCommandExecutor.h"

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/Pipeline/GLPrimitiveAssembly.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Resources/AttachmentManager.h"
#include "GfxDriver/Resources/IndirectDrawBuffer.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/RenderPass.h"

namespace gfx {
namespace GL {

GLCommandExecutor::GLCommandExecutor(const DeviceContext& device_context)
    : gl_context_{*OpenGLContext::getGLFromDevice(device_context)}
    , bound_pipeline_{nullptr}
    , restore_framebuffer_{nullptr}
    , subpass_index_{0} {}

const DeviceContext& GLCommandExecutor::getDeviceContext() const {
  return gl_context_;
}

void GLCommandExecutor::setRenderArea(uint32_t x,
                                      uint32_t y,
                                      uint32_t width,
                                      uint32_t height) {
  gl_context_.setViewport(x, y, width, height);
}

void GLCommandExecutor::setDefaultViewportAndRenderArea(uint32_t x,
                                                        uint32_t y,
                                                        uint32_t width,
                                                        uint32_t height) {
  gl_context_.setViewport(x, y, width, height);
}

void GLCommandExecutor::resetState(bool abort_on_exception) {
  // disable exceptions during cleanup. GL errors will be logged as non-fatal
  // warnings
  auto gl_exception_disable = GLScopeDisableExceptions();
  try {
    subpass_index_ = 0;
    if (bound_pipeline_) {
      gl_context_.unbindPipeline();
      bound_pipeline_ = nullptr;
    }
    if (framebuffer_) {
      framebuffer_->getAttachmentManager().setEnabledAttachments(restore_attachments_);
      restore_attachments_.clear();
    }
    if (restore_framebuffer_ != nullptr) {
      restore_framebuffer_ = nullptr;
      gl_context_.bindFramebuffer(restore_framebuffer_);
    }
  } catch (...) {
    // This is bad
    // If the original exception was an out of gpu memory exception ignore
    // this secondary exception, and let the original rethrow. The renderer
    // rebuild may clean it up
    // Any other exception means we are now in a completely unknown state,
    // so CHECK and crash
    if (abort_on_exception) {
      CHECK(false) << "A fatal error occured attempting to reset GLCommandExecutor state";
    }
  }
}

void GLCommandExecutor::submitCommandSequence(
    const std::string_view name,
    CommandList::SubmitType submit_type,
    const std::vector<SemaphoreHandle>& wait_semaphores,
    const std::vector<SemaphoreHandle>& signal_semaphores) {}

void GLCommandExecutor::submitCommandBatch() {
  gl_context_.flush();
}

void GLCommandExecutor::waitForCompletion(bool is_profiling_run) {
  if (is_profiling_run) {
    gl_context_.finish();
  }
}

//
// Commands
//
void GLCommandExecutor::beginRenderPass(RenderPass& render_pass,
                                        Framebuffer& framebuffer) {
  render_pass_ = static_cast<GLRenderPass*>(&render_pass);
  framebuffer_ = &framebuffer;
  subpass_index_ = 0;

  restore_framebuffer_ = gl_context_.getBoundFramebuffer();
  gl_context_.bindFramebuffer(&framebuffer);

  auto& attachment_manager = framebuffer_->getAttachmentManager();
  restore_attachments_ = attachment_manager.getEnabledAttachments();

  auto const clear_bits = render_pass_->getClearBits();
  if (any_bits_set(clear_bits)) {
    // Set draw buffers for attachments to clear
    attachment_manager.setEnabledAttachments(render_pass_->getAttachmentsToClear());
    framebuffer_->activateEnabledAttachmentsForDrawing();
    gl_context_.clearAttachmentsToZero(render_pass_->getClearBits());
  }

  // Set draw buffers for render attachments
  attachment_manager.setEnabledAttachments(render_pass_->getSubpassAttachments(0));
  framebuffer_->activateEnabledAttachmentsForDrawing();
}

void GLCommandExecutor::endRenderPass() {
  render_pass_ = nullptr;
  subpass_index_ = 0;

  framebuffer_->getAttachmentManager().setEnabledAttachments(restore_attachments_);
  framebuffer_ = nullptr;
  gl_context_.bindFramebuffer(restore_framebuffer_);
  restore_framebuffer_ = nullptr;
  restore_attachments_.clear();

  if (bound_pipeline_) {
    gl_context_.unbindPipeline();
    bound_pipeline_ = nullptr;
  }
}

void GLCommandExecutor::nextSubpass() {
  CHECK(render_pass_);
  CHECK(framebuffer_);
  if (++subpass_index_ < render_pass_->getNumSubpasses()) {
    framebuffer_->getAttachmentManager().setEnabledAttachments(
        render_pass_->getSubpassAttachments(subpass_index_));
    framebuffer_->activateEnabledAttachmentsForDrawing();

    auto dependencies = render_pass_->getSubpassDependencyBits(subpass_index_);
    if (any_bits_set(dependencies & (SubpassDependencyBits::kFragmentShaderRead |
                                     SubpassDependencyBits::kFragmentShaderWrite))) {
      gl_context_.memoryBarrier(ImageMemoryBarrierType::kStorageImageWriteRead);
    }
  }
}

void GLCommandExecutor::setViewport(uint32_t x,
                                    uint32_t y,
                                    uint32_t width,
                                    uint32_t height) {
  gl_context_.setViewport(0, 0, width, height);
}

gl::GLenum GLCommandExecutor::bindPipelineAndGetPrimitiveMode(Pipeline& pipeline) {
  // check if already bound pipeline is null or different
  if (bound_pipeline_ != &pipeline) {
    if (bound_pipeline_) {
      gl_context_.unbindPipeline();
      bound_pipeline_ = nullptr;
    }
    gl_context_.bindPipeline(pipeline);
    bound_pipeline_ = &pipeline;
  }
  CHECK(bound_pipeline_);
  return primitive_topology_to_gl_enum(bound_pipeline_->getTopology());
}

void GLCommandExecutor::drawFullScreenQuad(Pipeline& pipeline) {
  bindPipelineAndGetPrimitiveMode(pipeline);
  gl_context_.drawFullscreenQuad();
}

void GLCommandExecutor::drawVertices(Pipeline& pipeline,
                                     const VertexBuffer& vertex_buffer,
                                     uint32_t vertex_count,
                                     uint64_t offset_bytes,
                                     uint32_t first_vertex,
                                     uint32_t instance_count,
                                     uint32_t start_instance) {
  auto primitive_mode = bindPipelineAndGetPrimitiveMode(pipeline);
  CHECK_GE(instance_count, 1U);
  if (instance_count > 1) {
    gl_context_.drawInstancedVertexBuffers(
        primitive_mode, first_vertex, vertex_count, start_instance, instance_count);
  } else {
    gl_context_.drawVertexBuffers(primitive_mode, first_vertex, vertex_count);
  }
}

void GLCommandExecutor::drawVertices(Pipeline& pipeline,
                                     const VertexBufferRefs& vertex_buffer_refs,
                                     uint32_t vertex_count,
                                     uint32_t first_vertex,
                                     uint32_t instance_count,
                                     uint32_t start_instance) {
  // should only be called from SymbolMark with two VBOs
  CHECK_EQ(vertex_buffer_refs.size(), 2U);
  // just call the other method to avoid code duplication
  drawVertices(pipeline,
               vertex_buffer_refs[0].vertex_buffer,
               vertex_count,
               0u,
               first_vertex,
               instance_count,
               start_instance);
}

void GLCommandExecutor::drawIndirect(Pipeline& pipeline,
                                     const VertexBuffer& vertex_buffer,
                                     const IndirectDrawVertexBuffer& buffer,
                                     uint32_t draw_count,
                                     uint32_t first_index) {
  auto primitive_mode = bindPipelineAndGetPrimitiveMode(pipeline);
  gl_context_.bindIndirectDrawVertexBuffer(&buffer);
  gl_context_.drawIndirectVertexBuffers(primitive_mode, first_index, draw_count);
}

void GLCommandExecutor::drawIndirectIndexed(Pipeline& pipeline,
                                            const VertexBuffer& vertex_buffer,
                                            const IndexBuffer& index_buffer,
                                            const IndirectDrawIndexBuffer& buffer,
                                            uint32_t draw_count,
                                            uint32_t first_index) {
  auto primitive_mode = bindPipelineAndGetPrimitiveMode(pipeline);
  gl_context_.bindIndirectDrawIndexBuffer(&buffer);
  gl_context_.drawIndirectIndexBuffers(primitive_mode, first_index, draw_count);
}

void GLCommandExecutor::drawIndexed(Pipeline& pipeline,
                                    const VertexBuffer& vertex_buffer,
                                    const IndexBuffer& index_buffer,
                                    uint32_t index_count,
                                    uint32_t first_index,
                                    uint32_t instance_count,
                                    uint32_t first_instance) {
  auto primitive_mode = bindPipelineAndGetPrimitiveMode(pipeline);
  gl_context_.drawInstancedIndexBuffers(
      primitive_mode, first_index, index_count, first_instance, instance_count);
}

void GLCommandExecutor::drawIndexed(Pipeline& pipeline,
                                    const VertexBufferRefs& vertex_buffer_refs,
                                    const IndexBuffer& index_buffer,
                                    uint32_t index_count,
                                    uint32_t first_index,
                                    uint32_t instance_count,
                                    uint32_t first_instance) {
  auto primitive_mode = bindPipelineAndGetPrimitiveMode(pipeline);
  gl_context_.drawInstancedIndexBuffers(
      primitive_mode, first_index, index_count, first_instance, instance_count);
}

void GLCommandExecutor::drawMeshTasksNV(Pipeline& pipeline,
                                        uint32_t task_count,
                                        uint32_t first_task) {
  bindPipelineAndGetPrimitiveMode(pipeline);
  gl_context_.drawMeshTasksNV(task_count, first_task);
}

void GLCommandExecutor::fillBuffer(const Buffer& buffer,
                                   uint32_t data,
                                   uint64_t num_bytes,
                                   uint64_t offset) {
  gl_context_.fillBuffer(buffer, data, num_bytes, offset);
}

void GLCommandExecutor::copyBuffer(const Buffer& src_buffer,
                                   const Buffer& dst_buffer,
                                   uint64_t num_bytes,
                                   uint64_t src_offset,
                                   uint64_t dst_offset) {
  gl_context_.copyBuffer(src_buffer, dst_buffer, num_bytes, src_offset, dst_offset);
}

void GLCommandExecutor::clearFramebufferAttachment(Framebuffer& framebuffer,
                                                   Framebuffer::Attachment attachment) {
  auto* texture = framebuffer.getAttachmentManager().getAttachmentTexture(attachment);
  CHECK(texture);
  texture->clearPixels();
}

void GLCommandExecutor::clearTexture(Texture& texture, ImageLayout final_layout) {
  texture.clearPixels();
}

void GLCommandExecutor::imageMemoryBarrier(Texture& texture,
                                           ImageMemoryBarrierType barrier_type,
                                           std::optional<ImageLayout> to_layout) {
  gl_context_.memoryBarrier(barrier_type);
}

void GLCommandExecutor::setPushConstantUInt32(Pipeline& pipeline,
                                              std::string_view name,
                                              ShaderStageBits shader_stages,
                                              uint32_t value,
                                              uint32_t) {
  const_cast<Material*>(pipeline.getMaterial())->setUniformAttribute(name, value);
}

void GLCommandExecutor::dispatchCompute(Pipeline& pipeline,
                                        uint32_t specialization_id,
                                        uint32_t group_count_x,
                                        uint32_t group_count_y,
                                        uint32_t group_count_z) {
  bindPipelineAndGetPrimitiveMode(pipeline);
  gl_context_.dispatchCompute(group_count_x, group_count_y, group_count_z);
}

}  // namespace GL
}  // namespace gfx
