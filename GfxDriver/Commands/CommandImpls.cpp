#include "GfxDriver/Commands/CommandImpls.h"
#include "GfxDriver/Commands/CommandExecutor.h"

namespace gfx {

void CmdBeginRenderPass::executeImpl(CommandExecutor& executor) {
  executor.beginRenderPass(
      render_pass, framebuffer, x, y, width, height, do_set_viewport, clear_to_zero);
}

void CmdEndRenderPass::executeImpl(CommandExecutor& executor) {
  executor.endRenderPass();
}

void CmdNextSubpass::executeImpl(CommandExecutor& executor) {
  executor.nextSubpass();
}

void CmdSetViewport::executeImpl(CommandExecutor& executor) {
  executor.setViewport(x, y, width, height);
}

void CmdDrawFullscreenQuad::executeImpl(CommandExecutor& executor) {
  executor.drawFullScreenQuad(pipeline);
}

void CmdSetSamplerAttribute::executeImpl(CommandExecutor& executor) {
  executor.setSamplerAttribute(material, attr_name, texture);
}

}  // namespace gfx
