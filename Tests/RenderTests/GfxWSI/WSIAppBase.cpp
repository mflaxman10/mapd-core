#include "Tests/RenderTests/GfxWSI/WSIAppBase.h"

const uint32_t kWidth = 1024;
const uint32_t kHeight = 768;

WSIAppBase::WSIAppBase()
    : wsi_{nullptr}
    , window_width{kWidth}
    , window_height{kHeight}
    , render_is_dirty_{true} {}

bool WSIAppBase::run() {
  try {
    // Create GfxContext and create a DeviceContext
    gfxInit();

    // Init app resources
    appInit();

    // Set callbacks in WSI implementation
    setWSICallbacks();

    // Make window visible
    wsi_->setWindowVisibility(true);

    // Loop until app window closes
    while (!wsi_->windowShouldClose()) {
      if (render_is_dirty_) {
        render();
        render_is_dirty_ = false;
      }

      // Use pollEvents for continuous rendering
      // wsi_->pollEvents();

      // Use waitEvents if rendering only needs to happen after an event
      wsi_->waitEvents(1.0f);
    }

    // Wait until device is done
    device_->waitIdle();

    // Tear everything down
    appShutdown();
  } catch (std::exception& e) {
    LOG(ERROR) << e.what() << std::endl;
    return false;
  }
  return true;
}

void WSIAppBase::gfxInit() {
  WindowSystemCreateInfo wsi_ci = {};
  wsi_ci.is_visible_on_create = false;
  wsi_ci.width = window_width;
  wsi_ci.height = window_height;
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
