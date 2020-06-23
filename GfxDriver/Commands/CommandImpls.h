#pragma once

#include "GfxDriver/Commands/CommandList.h"

namespace gfx {

struct CmdBeginRenderPass final : public Command<CmdBeginRenderPass> {
  Framebuffer* framebuffer;
  uint32_t x;
  uint32_t y;
  uint32_t width;
  uint32_t height;
  bool clear_to_zero;
  CmdBeginRenderPass(Framebuffer* framebuffer,
                     uint32_t x,
                     uint32_t y,
                     uint32_t width,
                     uint32_t height,
                     bool clear_to_zero)
      : framebuffer{framebuffer}
      , x{x}
      , y{y}
      , width{width}
      , height{height}
      , clear_to_zero{clear_to_zero} {}
  void executeImpl(CommandExecutor& executor);
};

struct CmdEndRenderPass final : public Command<CmdEndRenderPass> {
  CmdEndRenderPass() = default;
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
  Pipeline* pipeline;
  CmdDrawFullscreenQuad(Pipeline* pipeline) : pipeline{pipeline} {}
  void executeImpl(CommandExecutor& executor);
};

}  // namespace gfx
