#include "GfxDriver/Commands/CommandImpls.h"
#include "GfxDriver/Commands/CommandExecutor.h"

namespace gfx {

void CmdBeginRenderPass::executeImpl(CommandExecutor& executor) {
  executor.beginRenderPass(render_pass, framebuffer);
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

void CmdDrawVerticesSingle::executeImpl(CommandExecutor& executor) {
  executor.drawVertices(pipeline,
                        vertex_buffer,
                        vertex_count,
                        offset_bytes,
                        first_vertex,
                        instance_count,
                        start_instance);
}

void CmdDrawVerticesMulti::executeImpl(CommandExecutor& executor) {
  executor.drawVertices(pipeline,
                        vertex_buffer_refs,
                        vertex_count,
                        first_vertex,
                        instance_count,
                        start_instance);
}

void CmdDrawIndirect::executeImpl(CommandExecutor& executor) {
  executor.drawIndirect(
      pipeline, vertex_buffer, indirect_buffer, draw_count, first_index);
}

void CmdDrawIndirectIndexed::executeImpl(CommandExecutor& executor) {
  executor.drawIndirectIndexed(
      pipeline, vertex_buffer, index_buffer, indirect_buffer, draw_count, first_index);
}

void CmdDrawIndexedSingle::executeImpl(CommandExecutor& executor) {
  executor.drawIndexed(pipeline,
                       vertex_buffer,
                       index_buffer,
                       index_count,
                       start_index,
                       instance_count,
                       start_instance);
}

void CmdDrawIndexedMulti::executeImpl(CommandExecutor& executor) {
  executor.drawIndexed(pipeline,
                       vertex_buffer_refs,
                       index_buffer,
                       index_count,
                       start_index,
                       instance_count,
                       start_instance);
}

void CmdDrawMeshTasksNV::executeImpl(CommandExecutor& executor) {
  executor.drawMeshTasksNV(pipeline, task_count, first_task);
}

void CmdTransitionFramebufferLayout::executeImpl(CommandExecutor& executor) {
  executor.transitionFramebufferLayout(framebuffer, layout);
}

void CmdClearFramebufferAttachment::executeImpl(CommandExecutor& executor) {
  executor.clearFramebufferAttachment(framebuffer, attachment);
}

void CmdClearPixelsTexture2d::executeImpl(CommandExecutor& executor) {
  executor.clearPixels(texture);
}

void CmdClearPixelsTexture2dArray::executeImpl(CommandExecutor& executor) {
  executor.clearPixels(texture_array);
}

void CmdImageMemoryBarrierTexture2d::executeImpl(CommandExecutor& executor) {
  executor.imageMemoryBarrier(texture, barrier_type, to_layout);
}

void CmdImageMemoryBarrierTexture2dArray::executeImpl(CommandExecutor& executor) {
  executor.imageMemoryBarrier(texture_array, barrier_type, to_layout);
}

void CmdSetPushConstantUInt32::executeImpl(CommandExecutor& executor) {
  executor.setPushConstantUInt32(pipeline, name, shader_stage, value);
}

void CmdSetIntUniformAttribute::executeImpl(CommandExecutor& executor) {
  executor.setIntUniformAttribute(material, name, value);
}

void CmdDispatchCompute::executeImpl(CommandExecutor& executor) {
  executor.dispatchCompute(pipeline, group_count_x, group_count_y, group_count_z);
}

}  // namespace gfx
