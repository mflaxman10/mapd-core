#pragma once

#include "GfxDriver/Commands/CommandList.h"

#include <string_view>

namespace gfx {

struct CmdBeginRenderPass final : public Command<CmdBeginRenderPass> {
  RenderPass* render_pass;
  Framebuffer* framebuffer;
  uint32_t x;
  uint32_t y;
  uint32_t width;
  uint32_t height;
  bool do_set_viewport;
  bool clear_to_zero;
  CmdBeginRenderPass(RenderPass* render_pass,
                     Framebuffer* framebuffer,
                     uint32_t x,
                     uint32_t y,
                     uint32_t width,
                     uint32_t height,
                     bool do_set_viewport,
                     bool clear_to_zero)
      : render_pass{render_pass}
      , framebuffer{framebuffer}
      , x{x}
      , y{y}
      , width{width}
      , height{height}
      , do_set_viewport{do_set_viewport}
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
  Pipeline* pipeline;
  CmdDrawFullscreenQuad(Pipeline* pipeline) : pipeline{pipeline} {}
  void executeImpl(CommandExecutor& executor);
};

struct CmdSetSamplerAttribute final : public Command<CmdSetSamplerAttribute> {
  Material* material;
  std::string_view attr_name;
  Texture2d* texture;
  CmdSetSamplerAttribute(Material* material,
                         std::string_view attr_name,
                         Texture2d* texture)
      : material{material}, attr_name{attr_name}, texture{texture} {}
  void executeImpl(CommandExecutor& executor);
};

}  // namespace gfx
