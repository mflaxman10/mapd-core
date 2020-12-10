#pragma once

#include <memory>

#include <boost/noncopyable.hpp>

#include "GfxDriver/Enums.h"
#include "GfxDriver/ShaderCompiler/Types.h"
#include "GfxDriver/Types.h"

namespace gfx {

class GfxContext : boost::noncopyable {
 public:
  explicit GfxContext(DriverType primary_driver,
                      LibraryUqPtr shader_library,
                      bool allow_egl_release_thread = true);
  GfxContext() = delete;
  ~GfxContext();

  // Access the primary driver selected at startup
  const DriverInstance& getPrimaryDriver() const;

  // Non-device bound system components
  const ShaderManager& getShaderManager() const;

  // Retrieve a specific driver, created on demand (DO NOT USE)
  // ShaderManager generated shaders currently only work with the primary driver
  // This is for use in interop testing only and should NOT be used for general
  // development
  const DriverInstance& getDriver(DriverType driver_selector);

 private:
  ShaderManagerUqPtr shader_mgr_;
  DriverInstanceUqPtr drivers_[kNumDriverTypes];
  const DriverType primary_driver_;
  bool allow_egl_release_thread_;
};

}  // namespace gfx
