#include "GfxDriver/Commands/CommandList.h"

#include <exception>

#include "GfxDriver/Commands/CommandExecutor.h"
#include "GfxDriver/Commands/CommandImpls.h"
#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/RenderError.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "Shared/Logger.h"

namespace gfx {

//
// CommandList class
//
CommandList::CommandList(CommandExecutor& executor)
    : executor_{executor}
    , command_count_{0}
    , root_{nullptr}
    , next_link_{nullptr}
    , is_inside_renderpass_{false}
    , renderpass_has_viewport_{false} {}

BaseCommand* CommandList::alloc(uint32_t size, size_t alignment) {
  BaseCommand* rtn = static_cast<BaseCommand*>(arena_.alloc(size, alignment));

  if (next_link_ != nullptr) {
    *next_link_ = rtn;
  } else if (root_ == nullptr) {
    root_ = rtn;
  }
  next_link_ = &rtn->next;
  command_count_++;
  return rtn;
}

void CommandList::clear() {
  command_count_ = 0;
  root_ = nullptr;
  next_link_ = nullptr;
  is_inside_renderpass_ = false;
  renderpass_has_viewport_ = false;
  arena_.clear();
}

void CommandList::flush() {
  RENDER_LOG_SCOPE();
  CHECK_NE(is_inside_renderpass_, true) << "beginRenderPass must be followed by "
                                           "endRenderPass before flushing command buffer";
  execute();
  clear();
}

void CommandList::execute() {
  CommandListIterator itr(*this);
  DeviceContext::ContextGuard ctx_guard(&executor_.getDeviceContext(), true);
  try {
    while (itr.hasCommandsRemaining()) {
      auto* command = itr.getNextCommand();
      command->execute(executor_);
    }
  } catch (OutOfGpuMemoryError& e) {
    auto current_exception = std::current_exception();
    clear();
    // don't abort if an exception throws during state cleanup
    // to allow out of gpu memory to propagate
    executor_.resetState(false);
    std::rethrow_exception(current_exception);
  } catch (...) {
    auto current_exception = std::current_exception();
    clear();
    // abort if exceptions are thrown as we are in an unknown state
    executor_.resetState(true);
    std::rethrow_exception(current_exception);
  }
}

//
// CommandList command insertion methods
//
CommandList& CommandList::setViewport(uint32_t x,
                                      uint32_t y,
                                      uint32_t width,
                                      uint32_t height) {
  addCommand<CmdSetViewport>(x, y, width, height);
  return *this;
}

CommandList& CommandList::beginRenderPass(RenderPass* render_pass,
                                          Framebuffer* framebuffer,
                                          uint32_t x,
                                          uint32_t y,
                                          uint32_t width,
                                          uint32_t height,
                                          bool clear_to_zero) {
  CHECK_EQ(is_inside_renderpass_, false)
      << "beginRenderPass must not be called while inside a render pass";
  addCommand<CmdBeginRenderPass>(
      render_pass, framebuffer, x, y, width, height, true, clear_to_zero);
  is_inside_renderpass_ = true;
  renderpass_has_viewport_ = true;
  return *this;
}

CommandList& CommandList::beginRenderPass(RenderPass* render_pass,
                                          Framebuffer* framebuffer,
                                          bool clear_to_zero) {
  CHECK_EQ(is_inside_renderpass_, false)
      << "beginRenderPass must not be called while inside a render pass";
  addCommand<CmdBeginRenderPass>(
      render_pass, framebuffer, 0, 0, 0, 0, false, clear_to_zero);
  is_inside_renderpass_ = true;
  renderpass_has_viewport_ = false;
  return *this;
}

CommandList& CommandList::endRenderPass() {
  CHECK(is_inside_renderpass_);
  addCommand<CmdEndRenderPass>();
  is_inside_renderpass_ = false;
  renderpass_has_viewport_ = false;
  return *this;
}

CommandList& CommandList::nextSubpass() {
  CHECK(is_inside_renderpass_);
  addCommand<CmdNextSubpass>();
  return *this;
}

CommandList& CommandList::drawFullscreen(Pipeline* pipeline) {
  CHECK_EQ(is_inside_renderpass_, true)
      << "Command must be recording inside a render pass";
  if (!renderpass_has_viewport_) {
    CHECK(pipeline->getDynamicStateBits() & Pipeline::DynamicStateBits::kViewport)
        << "Pipeline must support dymamic viewports";
  }
  addCommand<CmdDrawFullscreenQuad>(pipeline);
  return *this;
}

CommandList& CommandList::setSamplerAttribute(Material* material,
                                              std::string_view attr_name,
                                              Texture2d* texture) {
  addCommand<CmdSetSamplerAttribute>(material, attr_name, texture);
  return *this;
}

//
// CommandListIterator class
//
CommandListIterator::CommandListIterator(const CommandList& list)
    : current_command_{list.getRootCommand()}
    , num_list_commands_{list.getCount()}
    , num_iterated_commands_{0} {}

CommandListIterator::~CommandListIterator() {
  LOG_IF(WARNING, hasCommandsRemaining())
      << "Destroying gfx::CommandListIterator with pending commands";
}

bool CommandListIterator::hasCommandsRemaining() const {
  return num_iterated_commands_ != num_list_commands_;
}

BaseCommand* CommandListIterator::getNextCommand() {
  BaseCommand* rtn = current_command_;
  if (current_command_ != nullptr) {
    current_command_ = current_command_->next;
    num_iterated_commands_++;
  }
  return rtn;
}

}  // namespace gfx
