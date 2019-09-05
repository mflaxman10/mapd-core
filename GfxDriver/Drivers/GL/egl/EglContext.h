#pragma once

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/egl/EglPlatform.h"

namespace GfxDriver {
namespace GL {

class EglContext : public OpenGLContext {
 public:
  explicit EglContext(const BaseDriver& driver,
                      const RendererSettings& settings,  // required for OpenGLContext
                      EglPlatform& platform,
                      EglDeviceInfo& device_info);
  ~EglContext() override;

  // from DeviceContext
  DeviceId getGpuId() const override { return device_info_.cuda_handle; }

 private:
  void makeActiveOnCurrentThreadImpl() final;
  void makeInactiveImpl() final;

  EglPlatform& platform_;
  EglDeviceInfo& device_info_;

  friend class EglPlatform;
};

}  // namespace GL
}  // namespace GfxDriver
