#include "GfxDriver/GfxContext.h"

#include "GfxDriver/DriverInstance.h"
#include "GfxDriver/RenderDoc/RenderDoc.h"
#include "GfxDriver/ShaderCompiler/Library.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "Logger/Logger.h"
#include "Shared/scope.h"

namespace gfx {

#ifndef HAVE_CUDA
#define USE_EGL_ICD_ALLOWLIST 1
#else
#define USE_EGL_ICD_ALLOWLIST 0
#endif

namespace {
#ifdef HAVE_VULKAN
static int max_driver_index = 1;
#else
static int max_driver_index = 0;
#endif

#if USE_EGL_ICD_ALLOWLIST
static constexpr char g_icd_allowlist_env_key[] = "__EGL_VENDOR_LIBRARY_FILENAMES";
[[maybe_unused]] static constexpr char g_icd_allowlist_nvidia[] =
    "/usr/share/glvnd/egl_vendor.d/10_nvidia.json:/etc/glvnd/egl_vendor.d/"
    "10_nvidia.json:/usr/local/share/glvnd/egl_vendor.d/10_nvidia.json";
[[maybe_unused]] static constexpr char g_icd_allowlist_mesa[] =
    "/usr/share/glvnd/egl_vendor.d/50_mesa.json:/etc/glvnd/egl_vendor.d/50_mesa.json:/"
    "usr/local/share/glvnd/egl_vendor.d/50_mesa.json";
#endif
}  // namespace

GfxContext::GfxContext(DriverType primary_driver,
                       GfxUsage usage,
                       LibraryUqPtr shader_library,
                       uint32_t command_timeout_ms)
    : primary_driver_{primary_driver}, command_timeout_ms_{command_timeout_ms} {
  auto primary_driver_index = static_cast<int>(primary_driver);
  CHECK_LE(primary_driver_index, max_driver_index)
      << "Invalid primary gfxdriver selected";

#if USE_EGL_ICD_ALLOWLIST
  bool do_unset_allowlist{false};
  if (!getenv(g_icd_allowlist_env_key)) {
    // Must occur before any egl queries
    // Only set a value if the key doesn't exist so as not to interfere with intentional
    // manipulation of the vendor list
    setenv(g_icd_allowlist_env_key, g_icd_allowlist_nvidia, 0);
    do_unset_allowlist = true;
  }
  ScopeGuard unset_egl_allowlist = [&]() {
    if (do_unset_allowlist) {
      unsetenv(g_icd_allowlist_env_key);
    }
  };
#endif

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
