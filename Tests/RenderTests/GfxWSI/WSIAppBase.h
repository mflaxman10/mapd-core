#pragma once

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/DriverInstance.h"
#include "GfxDriver/GfxContext.h"
#include "GfxDriver/ShaderCompiler/Library.h"
#include "GfxDriver/WSI/Enums.h"
#include "GfxDriver/WSI/WindowSystemIntegration.h"

using namespace gfx;

class WSIAppBase {
 public:
  WSIAppBase();
  virtual ~WSIAppBase() { appShutdown(); }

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

  std::unique_ptr<GfxContext> gfx_context_;
  std::unique_ptr<DeviceContext> device_;
  WindowSystemIntegration* wsi_;

  uint32_t window_width;
  uint32_t window_height;

 private:
  bool render_is_dirty_;

  void baseNotify_WindowResize(uint32_t width, uint32_t height) {
    window_width = width;
    window_height = height;
    render_is_dirty_ = true;
  }

  void baseNotify_KeyboardAction(WSIKeyboardKey key,
                                 const char* key_name,
                                 WSIKeyboardAction action,
                                 WSIKeyboardModBits mod_bits) {
    //  TODO: Automatic escape key support to close app
  }

  void setWSICallbacks() {
    // Window resized
    auto resize_cb = [this](auto&&... args) {
      baseNotify_WindowResize(std::forward<decltype(args)>(args)...);
      appNotify_WindowResize(std::forward<decltype(args)>(args)...);
    };
    wsi_->setCallback_WindowResized(resize_cb);

    // Keyboard action
    auto keyboard_cb = [this](auto&&... args) {
      baseNotify_KeyboardAction(std::forward<decltype(args)>(args)...);
      appNotify_KeyboardAction(std::forward<decltype(args)>(args)...);
    };
    wsi_->setCallback_KeyboardAction(keyboard_cb);

    // Mouse button
    auto mouse_button_cb = [this](auto&&... args) {
      appNotify_MouseButton(std::forward<decltype(args)>(args)...);
    };
    wsi_->setCallback_MouseButton(mouse_button_cb);

    // Cursor position
    auto cursor_pos_cb = [this](auto&&... args) {
      appNotify_CursorPos(std::forward<decltype(args)>(args)...);
    };
    wsi_->setCallback_CursorPos(cursor_pos_cb);
  }
};
