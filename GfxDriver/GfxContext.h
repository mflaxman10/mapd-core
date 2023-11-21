#pragma once

#include <memory>

#include <boost/noncopyable.hpp>

#include "GfxDriver/DeviceLimits.h"
#include "GfxDriver/Enums.h"
#include "GfxDriver/ShaderCompiler/Types.h"
#include "GfxDriver/Types.h"

namespace gfx {

class GfxContext : boost::noncopyable {
 public:
  explicit GfxContext(DriverType primary_driver,
                      GfxUsage usage,
                      LibraryUqPtr shader_library,
                      uint32_t command_timeout_ms,
                      const WindowSystemCreateInfo* wsi_ci = nullptr,
                      bool allow_raytracing_init = true);
  GfxContext() = delete;
  ~GfxContext();

  // Access the primary driver selected at startup
  const DriverInstance& getPrimaryDriver() const;

  // Non-device bound system components
  const ShaderManager& getShaderManager() const;

  // Window system integration
  WindowSystemIntegration* getWSI() const;

  uint32_t getCommandTimeout() const;

  const DeviceLimits& getDeviceLimits() const;
  bool queryDeviceCapabilities(DeviceCapabilityBits capabilities) const;

 private:
  ShaderManagerUqPtr shader_mgr_;
  DriverInstanceUqPtr drivers_[kNumDriverTypes];
  const DriverType primary_driver_;
  uint32_t command_timeout_ms_;
};

}  // namespace gfx
