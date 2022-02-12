#include "GfxDriver/GfxContext.h"

#include "GfxDriver/DriverInstance.h"
#include "GfxDriver/RenderDoc/RenderDoc.h"
#include "GfxDriver/ShaderCompiler/Library.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "Logger/Logger.h"
#include "Shared/scope.h"

namespace gfx {

namespace {
static int max_driver_index = 0;
}

GfxContext::GfxContext(DriverType primary_driver,
                       GfxUsage usage,
                       LibraryUqPtr shader_library,
                       uint32_t command_timeout_ms)
    : primary_driver_{primary_driver}, command_timeout_ms_{command_timeout_ms} {
  auto primary_driver_index = static_cast<int>(primary_driver);
  CHECK_LE(primary_driver_index, max_driver_index)
      << "Invalid primary gfxdriver selected";

  drivers_[primary_driver_index] =
      std::make_unique<DriverInstance>(primary_driver, usage, *this);
  CHECK(drivers_[primary_driver_index]);

  CHECK(shader_library);
  shader_mgr_ = std::make_unique<ShaderManager>(std::move(shader_library),
                                                primary_driver_ == DriverType::kVulkan);
  CHECK(shader_mgr_);

#if ENABLE_RENDERDOC
  renderdoc::load();
#endif
}

GfxContext::~GfxContext() {
#if ENABLE_RENDERDOC
  renderdoc::unload();
#endif

  drivers_[static_cast<int>(DriverType::kVulkan)] = nullptr;
  shader_mgr_ = nullptr;
}

const DriverInstance& GfxContext::getPrimaryDriver() const {
  return *drivers_[static_cast<int>(primary_driver_)];
}

uint32_t GfxContext::getCommandTimeout() const {
  return command_timeout_ms_;
}

const DeviceLimits& GfxContext::getDeviceLimits() const {
  return getPrimaryDriver().getLimits();
}

const DriverInstance& GfxContext::getDriver(DriverType driver_selector, GfxUsage usage) {
  auto index = static_cast<int>(driver_selector);
  CHECK_LE(index, max_driver_index) << "Invalid gfxdriver requested";
  if (drivers_[index] == nullptr) {
    drivers_[index] = std::make_unique<DriverInstance>(driver_selector, usage, *this);
  }
  LOG_IF(INFO, driver_selector != primary_driver_)
      << "Secondary gfxdriver requested: " << index;
  return *drivers_[index];
}

const ShaderManager& GfxContext::getShaderManager() const {
  return *shader_mgr_;
}

}  // namespace gfx
