#include "Tests/RenderTests/GfxDriver/GfxDriverTestFixtures.h"

#include "GfxDriver/Commands/CommandExecutor.h"
#include "GfxDriver/Commands/CommandList.h"

namespace GfxDriverTests {

// Simple exception to test propagation
struct TestException : public std::exception {
  const char* what() const throw() override { return "Test Exception"; }
};

// Mock executor class to enable testing CommandList execution
// Can optionally be set to throw an exception during command processing
// to test exception handling by CommandList
class ExecutorMock : public CommandExecutor {
 public:
  explicit ExecutorMock(const DeviceContext& device_ctx) : device_ctx_{device_ctx} {}
  ~ExecutorMock() override = default;

  bool do_throw{false};

  void maybe_throw() {
    if (do_throw) {
      throw(TestException());
    }
  }

  // CommandExecutor
  const DeviceContext& getDeviceContext() const override { return device_ctx_; }
  void resetState(bool abort_on_exception) override {}

  void beginRenderPass(RenderPass* render_pass,
                       Framebuffer* framebuffer,
                       uint32_t x,
                       uint32_t y,
                       uint32_t width,
                       uint32_t height,
                       bool do_set_viewport,
                       bool clear_to_zero) override {
    maybe_throw();
  }
  void endRenderPass() override { maybe_throw(); }
  void nextSubpass() override { maybe_throw(); }

  void setViewport(uint32_t x, uint32_t y, uint32_t width, uint32_t height) override {
    maybe_throw();
  }
  void drawFullScreenQuad(Pipeline* pipeline) override { maybe_throw(); }
  void setSamplerAttribute(Material* material,
                           std::string_view attr_name,
                           Texture2d* texture) override {
    maybe_throw();
  }

 private:
  const DeviceContext& device_ctx_;
};

// Check if a pointer is aligned
bool is_aligned(void* ptr, uint32_t alignment) {
  return reinterpret_cast<std::uintptr_t>(ptr) % alignment == 0;
}

// Test that suballocations are properly aligned
TEST(MemoryArenaTest, TestAlignment) {
  MemoryArena arena(256);
  constexpr uint32_t alloc_size = 2;
  for (uint32_t alignment = 1; alignment < 7; ++alignment) {
    auto* ptr = arena.alloc(alloc_size, 1u << alignment);
    EXPECT_EQ(is_aligned(ptr, 1u << alignment), true);
  }
}

// Utility to fill a command list with valid but "empty" commands
constexpr int32_t cmd_list_count = 5;
void populate_command_list(CommandList& cmd_list) {
  cmd_list.beginRenderPass(nullptr, nullptr, 0, 0, 0, 0, false);
  cmd_list.setViewport(0, 0, 0, 0);
  cmd_list.drawFullscreen(nullptr);
  cmd_list.nextSubpass();
  cmd_list.endRenderPass();
}

// CommandList tests
TEST_F(OpenGLContextTest, CommandListTest) {
  auto& device_context = *this->device_contexts_[0];

  ExecutorMock executor(device_context);
  CommandList cmd_list(executor);
  populate_command_list(cmd_list);

  EXPECT_EQ(cmd_list.getCount(), cmd_list_count);
  EXPECT_EQ(cmd_list.hasCommands(), true);

  CommandListIterator list_itr(cmd_list);

  for (int32_t i = 0; i < cmd_list_count; ++i) {
    ASSERT_EQ(list_itr.hasCommandsRemaining(), true) << "expected command at i=" << i;
    auto* cmd = list_itr.getNextCommand();
    ASSERT_NE(cmd, nullptr) << "null command i=" << i;
    if (cmd != nullptr) {
      cmd->execute(executor);
    }
  }
  EXPECT_EQ(list_itr.hasCommandsRemaining(), false);

  cmd_list.clear();
  EXPECT_EQ(cmd_list.getCount(), 0);
  EXPECT_EQ(cmd_list.hasCommands(), false);

  // Test exception
  populate_command_list(cmd_list);
  executor.do_throw = true;
  EXPECT_THROW(cmd_list.flush(), TestException);
  EXPECT_EQ(cmd_list.hasCommands(), false);
}

}  // namespace GfxDriverTests
