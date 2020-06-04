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

  const DeviceContext& getDeviceContext() const;

  void resetState(bool abort_on_exception) final;

  // Persistent render area used for setting RenderPass render areas
  void setRenderArea(uint32_t x, uint32_t y, uint32_t width, uint32_t height);

  // Command sequence
  void beginCommandSequence() final {}
  void submitCommandSequence(bool wait_until_complete) final {}
  void waitForCompletion() final {}

  // Commands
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
  OpenGLContext& gl_context_;

  bool is_pipeline_bound_;

  const Framebuffer* restore_framebuffer_;
  Framebuffer::AttachmentVector restore_attachments_;

  // renderpass tracking
  GLRenderPass* render_pass_;
  Framebuffer* framebuffer_;
  uint32_t subpass_index_;
};

using GLCommandExecutorUqPtr = std::unique_ptr<GLCommandExecutor>;

}  // namespace GL
}  // namespace gfx
