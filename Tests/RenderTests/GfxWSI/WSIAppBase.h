#pragma once

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/DriverInstance.h"
#include "GfxDriver/Drivers/Vulkan/WSI/ImGuiBridge.h"
#include "GfxDriver/GfxContext.h"
#include "GfxDriver/ShaderCompiler/Library.h"
#include "GfxDriver/WSI/Enums.h"
#include "GfxDriver/WSI/WindowSystemIntegration.h"
#include "Tests/RenderTests/Utils/AttachmentUtils.h"

namespace gfx {

//
// main declaration
// use DECLARE_WSI_APP_MAIN passing derived class to macro
//
template <class AppClass>
int AppMain(int argc, char* argv[]) {
  auto app = std::make_unique<AppClass>();
  if (!app->init(argc, argv)) {
    return EXIT_FAILURE;
  }
  if (!app->run()) {
    return EXIT_FAILURE;
  }
  return EXIT_SUCCESS;
}

#define DECLARE_WSI_APP_MAIN(AppClass) \
  int main(int argc, char* argv[]) { return AppMain<AppClass>(argc, argv); }

//
// WSIAppBase class
//
class WSIAppBase {
 public:
  enum class RenderFrequency { kContinuous, kWhenDirty };

  WSIAppBase();
  virtual ~WSIAppBase() { appShutdown(); }

  bool init(int argc, char* argv[]);

  // Run the application main loop (called after appInit)
  virtual bool run();

 protected:
  // Required and used to set the window title (required)
  virtual std::string_view getAppName() const = 0;

  // Create GfxContext
  virtual void gfxInit();

  // Called from gfxInit just prior to creating the GfxContext
  virtual void shaderLibraryInit(Library& library) {}

  // Initialize all resources needed to render
  virtual void appInit() {}
  // Destroy resources needed to render
  virtual void appShutdown() {}

  // Render and present an image (required)
  virtual void render() = 0;

  // Set the dirty flag to trigger a redraw
  void setRenderDirty();

  // Optional callback notifications for derived app class
  // These run after any base class notifications
  virtual void appNotify_WindowResize(uint32_t width, uint32_t height) {}
  virtual void appNotify_KeyboardAction(WSIKeyboardKey key,
                                        const char* key_name,
                                        WSIKeyboardAction action,
                                        WSIKeyboardModBits mod_bits) {}
  virtual void appNotify_MouseButton(WSIMouseButton button,
                                     WSIMouseAction action,
                                     WSIKeyboardModBits mod_bits) {}
  virtual void appNotify_CursorPos(double x, double y) {}

  // System components
  std::unique_ptr<GfxContext> gfx_context_;
  std::unique_ptr<DeviceContext> device_;
  WindowSystemIntegration* wsi_;
  std::unique_ptr<ImGuiBridge> imgui_bridge_;

  // Render targets and framebuffer
  resource_ptr<Framebuffer> framebuffer_;
  RenderTargetReturn render_targets_;

  // Common state
  uint32_t window_width_;
  uint32_t window_height_;
  RenderFrequency render_frequency_;

 private:
  // Render loop state
  bool render_is_dirty_;
  bool should_exit_;

  // Callbacks
  void baseNotify_WindowResize(uint32_t width, uint32_t height);
  void baseNotify_KeyboardAction(WSIKeyboardKey key,
                                 const char* key_name,
                                 WSIKeyboardAction action,
                                 WSIKeyboardModBits mod_bits);

  void setWSICallbacks();
  void shutdown();
};

}  // namespace gfx
