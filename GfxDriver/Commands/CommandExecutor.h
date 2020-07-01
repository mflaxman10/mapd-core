#pragma once

#include <boost/noncopyable.hpp>

#include "GfxDriver/Resources/Types.h"

namespace gfx {

/**
 * CommandExecutor class
 *
 * Provides the execution interface to be called by Commands from a CommandList
 * GfxDrivers must implement a command executor that handles translating and
 * dispatching the commands to the graphics API in use. A single Command may
 * result in many API calls within the CommandExecutor
 * */
class CommandExecutor : boost::noncopyable {
 public:
  explicit CommandExecutor(const DeviceContext& device_context) {}
  CommandExecutor() = delete;
  virtual ~CommandExecutor() = default;

  virtual const DeviceContext& getDeviceContext() const = 0;

  // Attempt to clean up internal state. Should generally only be called
  // in exceptional cases, such as when an error occurs mid execution
  virtual void resetState(bool abort_on_exception) = 0;

  // Commands
  virtual void beginRenderPass(Framebuffer* framebuffer,
                               uint32_t x,
                               uint32_t y,
                               uint32_t width,
                               uint32_t height,
                               bool do_set_viewport,
                               bool clear_to_zero) = 0;
  virtual void endRenderPass() = 0;
  virtual void setViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height) = 0;
  virtual void drawFullScreenQuad(Pipeline* pipeline) = 0;
  virtual void setSamplerAttribute(Material* material,
                                   std::string_view attr_name,
                                   Texture2d* texture) = 0;
};

using CommandExecutorUqPtr = std::unique_ptr<CommandExecutor>;

}  // namespace gfx
