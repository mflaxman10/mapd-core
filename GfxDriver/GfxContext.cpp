#include "GfxDriver/GfxContext.h"

#include "GfxDriver/DriverInstance.h"
#include "GfxDriver/ShaderCompiler/Library.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "Shared/Logger.h"

namespace gfx {

namespace {
#ifdef HAVE_VULKAN
static int max_driver_index = 1;
#else
static int max_driver_index = 0;
#endif
}  // namespace

GfxContext::GfxContext(DriverType primary_driver, LibraryUqPtr shader_library)
    : primary_driver_{primary_driver} {
  auto primary_driver_index = static_cast<int>(primary_driver);
  CHECK_LE(primary_driver_index, max_driver_index)
      << "Invalid primary gfxdriver selected";

  drivers_[primary_driver_index] =
      std::make_unique<DriverInstance>(primary_driver, *this);
  CHECK(drivers_[primary_driver_index]);

  CHECK(shader_library);
  shader_mgr_ = std::make_unique<ShaderManager>(std::move(shader_library));
  CHECK(shader_mgr_);

  drivers_[primary_driver_index]->initShaderManager(*shader_mgr_);
}

GfxContext::~GfxContext() {
  // Vulkan must always be destroyed first, otherwise egl segfaults due
  // to the call to eglReleaseThread
  // See [BE-4735]
  drivers_[static_cast<int>(DriverType::kVulkan)] = nullptr;
  drivers_[static_cast<int>(DriverType::kOpenGL)] = nullptr;
  shader_mgr_ = nullptr;
}

const DriverInstance& GfxContext::getPrimaryDriver() const {
  return *drivers_[static_cast<int>(primary_driver_)];
}

const DriverInstance& GfxContext::getDriver(DriverType driver_selector) {
  auto index = static_cast<int>(driver_selector);
  CHECK_LE(index, max_driver_index) << "Invalid gfxdriver requested";
  if (drivers_[index] == nullptr) {
    drivers_[index] = std::make_unique<DriverInstance>(driver_selector, *this);
  }
  LOG_IF(INFO, driver_selector != primary_driver_)
      << "Secondary gfxdriver requested: " << index;
  return *drivers_[index];
}

const ShaderManager& GfxContext::getShaderManager() const {
  return *shader_mgr_;
}

}  // namespace gfx
