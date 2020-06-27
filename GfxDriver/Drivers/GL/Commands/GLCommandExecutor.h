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

  // Commands
  void beginRenderPass(RenderPass* render_pass,
                       Framebuffer* framebuffer,
                       uint32_t x,
                       uint32_t y,
                       uint32_t width,
                       uint32_t height,
                       bool do_set_viewport,
                       bool clear_to_zero) final;
  void endRenderPass() final;
  void nextSubpass() final;

  void setViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height) final;
  void drawFullScreenQuad(Pipeline* pipeline) final;
  void setSamplerAttribute(Material* material,
                           std::string_view attr_name,
                           Texture2d* texture) final;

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
