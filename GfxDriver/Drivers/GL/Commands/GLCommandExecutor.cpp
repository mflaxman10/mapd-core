#include "GfxDriver/Drivers/GL/Commands/GLCommandExecutor.h"

#include "GfxDriver/Drivers/GL/CheckGLError.h"
#include "GfxDriver/Drivers/GL/Pipeline/GLPrimitiveAssembly.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Resources/AttachmentManager.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/RenderPass.h"

namespace gfx {
namespace GL {

GLCommandExecutor::GLCommandExecutor(const DeviceContext& device_context)
    : gl_context_{*OpenGLContext::getGLFromDevice(device_context)}
    , is_pipeline_bound_{false}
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

void GLCommandExecutor::resetState(bool abort_on_exception) {
  // disable exceptions during cleanup. GL errors will be logged as non-fatal
  // warnings
  auto gl_exception_disable = GLScopeDisableExceptions();
  try {
    subpass_index_ = 0;
    if (is_pipeline_bound_) {
      is_pipeline_bound_ = false;
      gl_context_.unbindPipeline();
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

//
// Commands
//
void GLCommandExecutor::beginRenderPass(RenderPass& render_pass,
                                        Framebuffer& framebuffer,
                                        bool clear_to_zero) {
  render_pass_ = static_cast<GLRenderPass*>(&render_pass);
  framebuffer_ = &framebuffer;
  subpass_index_ = 0;

  restore_framebuffer_ = gl_context_.getBoundFramebuffer();
  gl_context_.bindFramebuffer(&framebuffer);

  auto& attachment_manager = framebuffer_->getAttachmentManager();
  restore_attachments_ = attachment_manager.getEnabledAttachments();
  framebuffer_->getAttachmentManager().setEnabledAttachments(
      render_pass_->getSubpassAttachments(0));

  if (clear_to_zero) {
    gl_context_.clearAttachmentsToZero();
  }
}

void GLCommandExecutor::endRenderPass() {
  render_pass_ = nullptr;
  subpass_index_ = 0;

  framebuffer_->getAttachmentManager().setEnabledAttachments(restore_attachments_);
  framebuffer_ = nullptr;
  gl_context_.bindFramebuffer(restore_framebuffer_);
  restore_framebuffer_ = nullptr;
  restore_attachments_.clear();

  if (is_pipeline_bound_) {
    gl_context_.unbindPipeline();
    is_pipeline_bound_ = false;
  }
}

void GLCommandExecutor::nextSubpass() {
  CHECK(render_pass_);
  CHECK(framebuffer_);
  gl_context_.flush();
  if (++subpass_index_ < render_pass_->getNumSubpasses()) {
    auto const& attachments = render_pass_->getSubpassAttachments(subpass_index_);
    framebuffer_->getAttachmentManager().setEnabledAttachments(attachments);
  }
}

void GLCommandExecutor::setViewport(uint32_t x,
                                    uint32_t y,
                                    uint32_t width,
                                    uint32_t height) {
  gl_context_.setViewport(0, 0, width, height);
}

void GLCommandExecutor::drawFullScreenQuad(Pipeline& pipeline) {
  if (is_pipeline_bound_) {
    gl_context_.unbindPipeline();
  }

  gl_context_.bindPipeline(pipeline);
  is_pipeline_bound_ = true;

  gl_context_.drawFullscreenQuad();
}

void GLCommandExecutor::drawVertices(Pipeline& pipeline,
                                     BufferWrapper& buffer,
                                     uint32_t start_index,
                                     uint32_t count) {
  if (is_pipeline_bound_) {
    gl_context_.unbindPipeline();
  }

  gl_context_.bindPipeline(pipeline);
  is_pipeline_bound_ = true;

  auto topology =
      primitive_topology_to_gl_enum(pipeline.getPrimitiveAssembly().getTopology());
  gl_context_.drawVertexBuffers(topology, start_index, count);
}

}  // namespace GL
}  // namespace gfx
