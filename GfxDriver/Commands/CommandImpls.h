#pragma once

#include "GfxDriver/Commands/CommandList.h"

#include <string_view>

namespace gfx {

struct CmdBeginRenderPass final : public Command<CmdBeginRenderPass> {
  RenderPass& render_pass;
  Framebuffer& framebuffer;
  bool clear_to_zero;
  CmdBeginRenderPass(RenderPass& render_pass,
                     Framebuffer& framebuffer,
                     bool clear_to_zero)
      : render_pass{render_pass}
      , framebuffer{framebuffer}
      , clear_to_zero{clear_to_zero} {}
  void executeImpl(CommandExecutor& executor);
};

struct CmdEndRenderPass final : public Command<CmdEndRenderPass> {
  CmdEndRenderPass() = default;
  void executeImpl(CommandExecutor& executor);
};

struct CmdNextSubpass final : public Command<CmdNextSubpass> {
  CmdNextSubpass() = default;
  void executeImpl(CommandExecutor& executor);
};

struct CmdSetViewport final : public Command<CmdSetViewport> {
  uint32_t x;
  uint32_t y;
  uint32_t width;
  uint32_t height;
  CmdSetViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height)
      : x{x}, y{y}, width{width}, height{height} {};
  void executeImpl(CommandExecutor& executor);
};

struct CmdDrawFullscreenQuad final : public Command<CmdDrawFullscreenQuad> {
  Pipeline& pipeline;
  CmdDrawFullscreenQuad(Pipeline& pipeline) : pipeline{pipeline} {}
  void executeImpl(CommandExecutor& executor);
};

struct CmdDrawVertices final : public Command<CmdDrawVertices> {
  Pipeline& pipeline;
  BufferWrapper& buffer;
  uint32_t start_index;
  uint32_t count;
  CmdDrawVertices(Pipeline& pipeline,
                  BufferWrapper& buffer,
                  uint32_t start_index,
                  uint32_t count)
      : pipeline{pipeline}, buffer{buffer}, start_index{start_index}, count{count} {}
  void executeImpl(CommandExecutor& executor);
};

}  // namespace gfx
