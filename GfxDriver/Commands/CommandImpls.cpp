#include "GfxDriver/Commands/CommandImpls.h"
#include "GfxDriver/Commands/CommandExecutor.h"

namespace gfx {

void CmdBeginRenderPass::executeImpl(CommandExecutor& executor) {
  executor.beginRenderPass(render_pass, framebuffer, clear_to_zero);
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

void CmdDrawVertices::executeImpl(CommandExecutor& executor) {
  executor.drawVertices(pipeline, buffer, start_index, count);
}

}  // namespace gfx
