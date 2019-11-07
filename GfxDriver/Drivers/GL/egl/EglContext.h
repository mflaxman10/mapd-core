#pragma once

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/egl/EglPlatform.h"

namespace GfxDriver {
namespace GL {

class EglContext : public OpenGLContext {
 public:
  explicit EglContext(const BaseDriver& driver,
                      EglPlatform& platform,
                      EglDeviceInfo& device_info);
  ~EglContext() override;

  // from DeviceContext
  const omnisci::UUID& getGpuUUID() const final { return device_info_.uuid; }
  const DeviceId getGpuId() const final { return device_info_.cuda_handle; }
  const DeviceLimits& getDeviceLimits() const final { return device_info_.limits; }

 private:
  void makeActiveOnCurrentThreadImpl() final;
  void makeInactiveImpl() final;

  EglPlatform& platform_;
  EglDeviceInfo& device_info_;

  friend class EglPlatform;
};

}  // namespace GL
}  // namespace GfxDriver
