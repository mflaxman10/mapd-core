#include "GfxDriver/Drivers/GL/Commands/GLCommandExecutor.h"

#include "GfxDriver/Drivers/GL/CheckGLError.h"

namespace gfx {
namespace GL {

GLCommandExecutor::GLCommandExecutor(const DeviceContext& device_context)
    : CommandExecutor(device_context)
    , gl_context_{*OpenGLContext::getGLFromDevice(device_context)}
    , is_pipeline_bound_{false}
    , restore_framebuffer_{nullptr} {}

void GLCommandExecutor::resetState(bool abort_on_exception) {
  // disable exceptions during cleanup. GL errors will be logged as non-fatal
  // warnings
  auto gl_exception_disable = GLScopeDisableExceptions();
  try {
    if (is_pipeline_bound_) {
      is_pipeline_bound_ = false;
      gl_context_.unbindPipeline();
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
void GLCommandExecutor::beginRenderPass(Framebuffer* framebuffer,
                                        uint32_t x,
                                        uint32_t y,
                                        uint32_t width,
                                        uint32_t height,
                                        bool clear_to_zero) {
  restore_framebuffer_ = gl_context_.getBoundFramebuffer();
  gl_context_.bindFramebuffer(framebuffer);
  if (clear_to_zero) {
    gl_context_.clearAttachmentsToZero();
  }
}

void GLCommandExecutor::endRenderPass() {
  gl_context_.bindFramebuffer(restore_framebuffer_);
  restore_framebuffer_ = nullptr;
  if (is_pipeline_bound_) {
    gl_context_.unbindPipeline();
    is_pipeline_bound_ = false;
  }
}

void GLCommandExecutor::setViewport(uint32_t x,
                                    uint32_t y,
                                    uint32_t width,
                                    uint32_t height) {
  gl_context_.setViewport(0, 0, width, height);
}

void GLCommandExecutor::drawFullScreenQuad(Pipeline* pipeline) {
  if (is_pipeline_bound_) {
    gl_context_.unbindPipeline();
  }

  gl_context_.bindPipeline(*pipeline);
  is_pipeline_bound_ = true;

  gl_context_.drawFullscreenQuad();
}

}  // namespace GL
}  // namespace gfx
