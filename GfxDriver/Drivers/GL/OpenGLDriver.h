#pragma once

#include <memory>
#include <set>
#include <string>
#include <string_view>

#include "GfxDriver/DriverInstance.h"
#include "Logger/Logger.h"

namespace gfx {
namespace GL {

class EglPlatform;

/**
 * Base class for OpenGL driver implementations. Handles some of the common required
 * methods that are not implementation specific.
 * */
class OpenGLDriver : public BaseDriver {
 public:
  OpenGLDriver();
  ~OpenGLDriver() override;

  // from BaseDriver
  std::string_view getName() const final { return "OpenGL"; }
  DriverType getDriverType() const final {
    CHECK(false);
    return DriverType::kVulkan;  // satisfy compiler
  }

  uint32_t getNumGpus() const final;
  bool queryCapabilities(const DeviceCapabilityBits capabilities) const final;
  const DeviceLimits& getLimits() const final;

 private:
  // From BaseDriver
  std::vector<omnisci::UUID> getUUIDs() const override;

  DeviceContextUqPtr createDeviceContextInternal(const omnisci::UUID& uuid,
                                                 const DeviceId gpu_id) final;

  // OpenGLDriver
  void initializePlatform();
  void initExtensionsAndCapabilities();
  bool supportsGLExtension(const std::string& extension) const;

  std::set<std::string> supported_gl_extensions_;
  DeviceCapabilityBits capabilities_;

  std::unique_ptr<EglPlatform> platform_;
};
}  // namespace GL
}  // namespace gfx
