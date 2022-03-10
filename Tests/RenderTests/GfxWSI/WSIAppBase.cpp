#include "Tests/RenderTests/GfxWSI/WSIAppBase.h"

#include <boost/program_options.hpp>
#include <iostream>

const uint32_t kWidth = 1024;
const uint32_t kHeight = 768;

namespace gfx {

WSIAppBase::WSIAppBase()
    : wsi_{nullptr}
    , window_width_{kWidth}
    , window_height_{kHeight}
    , render_frequency_{RenderFrequency::kContinuous}
    , render_is_dirty_{true}
    , should_exit_{false} {}

bool WSIAppBase::init(int argc, char* argv[]) {
  namespace po = boost::program_options;
  po::options_description desc("Options");
  desc.add_options()("help", "print help message");
  desc.add_options()("render-width,w",
                     po::value<unsigned>(&window_width_)->default_value(kWidth),
                     "Initial image width");
  desc.add_options()("render-height,h",
                     po::value<unsigned>(&window_height_)->default_value(kHeight),
                     "Initial image height");

  // ImGui options
  ImGuiOptions imgui_options;
  desc.add(imgui_options.getOptions());

  // Logger options
  logger::LogOptions log_options(argv[0]);
  // Change logger default options:
  // log INFO to console
  log_options.severity_clog_ = logger::Severity::INFO;
  // stderr only (no file logging)
  log_options.max_files_ = 0;  // stderr only by default
  log_options.set_options();

  // Add log options to program options for --help
  desc.add(log_options.get_options());

  // Process command line
  try {
    po::variables_map vm;
    po::store(po::command_line_parser(argc, argv).options(desc).run(), vm);

    // explicitly parse imgui options to allow vm.count checks in ImGuiOptions
    imgui_options.parseCommandLine(argc, argv);

    if (vm.count("help")) {
      std::cout << desc << "\n";
      return false;
    }
    po::notify(vm);
  } catch (boost::program_options::error& e) {
    std::cerr << "Usage Error: " << e.what() << std::endl;
    return false;
  }

  logger::init(log_options);

  try {
    // Create GfxContext and create a DeviceContext
    gfxInit();

    // TODO: ImGui .ini file support with program options
    // Pass an empty string for now to prevent any .ini usage
    imgui_bridge_ =
        std::make_unique<ImGuiBridge>(std::string(), *device_, *wsi_, imgui_options);

    // Init app resources
    appInit();
    CHECK(framebuffer_);

    // Update everything with window size
    device_->getCommandExecutor().setDefaultViewportAndRenderArea(
        0, 0, window_width_, window_height_);
    imgui_bridge_->setDisplaySize(window_width_, window_height_);

    // Set callbacks in WSI implementation
    setWSICallbacks();

    // Make window visible
    wsi_->setWindowVisibility(true);
  } catch (std::exception& e) {
    LOG(ERROR) << e.what() << std::endl;
    return false;
  }

  return true;
}

void WSIAppBase::gfxInit() {
  WindowSystemCreateInfo wsi_ci = {};
  wsi_ci.is_visible_on_create = false;
  wsi_ci.width = window_width_;
  wsi_ci.height = window_height_;
  wsi_ci.window_name = getAppName();

  auto library = std::make_unique<Library>();
  shaderLibraryInit(*library);

  gfx_context_ = std::make_unique<GfxContext>(
      DriverType::kVulkan, GfxUsage::kCudaInterop, std::move(library), 60000u, &wsi_ci);

  wsi_ = gfx_context_->getWSI();
  auto const& driver = gfx_context_->getPrimaryDriver();
  auto uuids = driver.getUUIDs();
  // TODO: ensure it can present
  device_ = driver.createDeviceContext(uuids[0], 0);
}

void WSIAppBase::setWSICallbacks() {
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

void WSIAppBase::baseNotify_WindowResize(uint32_t width, uint32_t height) {
  window_width_ = width;
  window_height_ = height;
  render_is_dirty_ = true;
  device_->getCommandExecutor().setDefaultViewportAndRenderArea(0, 0, width, height);
  imgui_bridge_->setDisplaySize(width, height);
  framebuffer_->resize(width, height);
}

void WSIAppBase::baseNotify_KeyboardAction(WSIKeyboardKey key,
                                           const char* key_name,
                                           WSIKeyboardAction action,
                                           WSIKeyboardModBits mod_bits) {
  if (key == WSIKeyboardKey::kEscape ||
      (key == WSIKeyboardKey::kC &&
       any_bits_set(mod_bits & WSIKeyboardModBits::kControl))) {
    should_exit_ = true;
  }
}

void WSIAppBase::setRenderDirty() {
  render_is_dirty_ = true;
}

bool WSIAppBase::run() {
  try {
    // Loop until app window closes
    while (!wsi_->windowShouldClose() && !should_exit_) {
      switch (render_frequency_) {
        case RenderFrequency::kContinuous:
          render();
          wsi_->pollEvents();
          break;

        case RenderFrequency::kWhenDirty:
          if (render_is_dirty_) {
            render();
            render_is_dirty_ = false;
          }
          wsi_->waitEvents(1.0f);
          break;
      }
      device_->resetCommandPools();
    }

    // Wait until device is done
    device_->waitIdle();

    // Tear everything down
    shutdown();
  } catch (std::exception& e) {
    LOG(ERROR) << e.what();
    return false;
  }
  return true;
}

void WSIAppBase::shutdown() {
  appShutdown();
  auto& resource_mgr = device_->getResourceManager();
  resource_mgr.destroyFramebuffer(std::move(framebuffer_));
  for (auto& texture : render_targets_.textures) {
    resource_mgr.destroyTexture(std::move(texture));
  }
}

}  // namespace gfx
