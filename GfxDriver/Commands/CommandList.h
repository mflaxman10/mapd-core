#pragma once

#include <boost/noncopyable.hpp>

#include "GfxDriver/Commands/MemoryArena.h"
#include "GfxDriver/Resources/Types.h"
#include "GfxDriver/Types.h"
#include "Shared/Logger.h"

namespace gfx {

class CommandExecutor;

/**
 * BaseCommand and Command
 *
 * Base and implementation template classes for command types
 * Commands are typically parameter containers that can be fed to
 * a graphics api dependent CommandExecutor to handle that command's action
 * */
struct BaseCommand {
  virtual void execute(CommandExecutor& executor) = 0;
  BaseCommand* next = nullptr;
};

template <typename TCommand>
struct Command : public BaseCommand {
  void execute(CommandExecutor& executor) final {
    TCommand* cmd = static_cast<TCommand*>(this);
    cmd->executeImpl(executor);
    cmd->~TCommand();
  }
};

/**
 * CommandList class
 *
 * Manages a linked list of commands allocated from a MemoryArena
 * Internally stores a CommandExecutor that is used to execute the
 * individual commands during a flush()
 * */
class CommandList : boost::noncopyable {
 public:
  explicit CommandList(CommandExecutor& executor);
  CommandList() = delete;
  ~CommandList() = default;

  int32_t getCount() const { return command_count_; }
  bool hasCommands() const { return command_count_ > 0; }
  BaseCommand* getRootCommand() const { return root_; }

  // Iterate command list, executing and destructing the commands.
  // The list is cleared upon completion.
  void flush();

  // Clear all commands in the list. Does NOT destruct the commands
  void clear();

  //
  // Command insertion
  // Create new commands in the command list, allocated from the arena
  //

  //
  // Free commands - do not need to be inside a RenderPass
  //
  CommandList& setViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height);

  //
  // RenderPass commands
  // begin/end and commands that must be issued inside a render pass
  // beginRenderPass must be followed by an endRenderPass or flush will fail
  //

  // beginRenderPass with viewport region
  // OpenGL will automatically call setViewport
  // Vulkan will pass region to VkCmdBeginRenderPass
  // Pipelines do not require dynamic viewport state
  CommandList& beginRenderPass(RenderPass* render_pass,
                               Framebuffer* framebuffer,
                               uint32_t x,
                               uint32_t y,
                               uint32_t width,
                               uint32_t height,
                               bool clear_to_zero);

  // beginRenderPass with no viewport
  // Viewport must be set manually
  // Vulkan pipelines MUST have dynamic viewport state
  CommandList& beginRenderPass(RenderPass* render_pass,
                               Framebuffer* framebuffer,
                               bool clear_to_zero);

  CommandList& endRenderPass();

  // Advance to the next subpass in the RenderPass
  CommandList& nextSubpass();

  //
  // Draw commands
  //
  CommandList& drawFullscreen(Pipeline* pipeline);

  //
  // Resource commands
  //

  // attr_name is NOT copied, so MUST outlive the command list
  CommandList& setSamplerAttribute(Material* material,
                                   std::string_view attr_name,
                                   Texture2d* texture);

 private:
  CommandExecutor& executor_;
  MemoryArena arena_;
  int32_t command_count_;
  BaseCommand* root_;        // list head pointer
  BaseCommand** next_link_;  // pointer to the tail command's next pointer

  bool is_inside_renderpass_;
  bool renderpass_has_viewport_;  // used to enforce pipeline dynamic state

  // Allocate a new command from the MemoryArena
  // Set root command if first command otherwise set next_link_
  BaseCommand* alloc(uint32_t size, size_t alignment);

  // Traverse the command list and execute and destruct them
  // Does not call clear on the memory arena
  void execute();

  // Allocate a new command of type COMMAND_TYPE with constructor arguments ARGS
  // Command is allocated from the memory arena and constructed with placement new
  template <typename COMMAND_TYPE, typename... ARGS>
  BaseCommand* addCommand(ARGS&&... args) {
    void* ptr = alloc(sizeof(COMMAND_TYPE), alignof(COMMAND_TYPE));
    BaseCommand* cmd =
        static_cast<BaseCommand*>(new (ptr) COMMAND_TYPE(std::forward<ARGS>(args)...));
    CHECK(cmd);
    return cmd;
  }
};

using CommandListUqPtr = std::unique_ptr<CommandList>;

/**
 * CommandListIterator class
 *
 * Utility class to simplify iterating the linked list of commands during
 * command list execution and testing
 * */
class CommandListIterator {
 public:
  explicit CommandListIterator(const CommandList& list);
  ~CommandListIterator();

  bool hasCommandsRemaining() const;
  BaseCommand* getNextCommand();

 private:
  BaseCommand* current_command_;
  int32_t num_list_commands_;
  int32_t num_iterated_commands_;
};

}  // namespace gfx
