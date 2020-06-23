#include "GfxDriver/Commands/CommandImpls.h"
#include "GfxDriver/Commands/CommandExecutor.h"

namespace gfx {

void CmdBeginRenderPass::executeImpl(CommandExecutor& executor) {
  executor.beginRenderPass(framebuffer, x, y, width, height, clear_to_zero);
}

void CmdEndRenderPass::executeImpl(CommandExecutor& executor) {
  executor.endRenderPass();
}

void CmdSetViewport::executeImpl(CommandExecutor& executor) {
  executor.setViewport(x, y, width, height);
}

void CmdDrawFullscreenQuad::executeImpl(CommandExecutor& executor) {
  executor.drawFullScreenQuad(pipeline);
}

}  // namespace gfx
