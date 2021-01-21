#pragma once

#include <functional>
#include <memory>
#include <vector>

// glbinding MUST be included before egl
#include <glbinding/Binding.h>

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <boost/noncopyable.hpp>

#include "GfxDriver/DeviceLimits.h"
#include "GfxDriver/Drivers/GL/OpenGLDriver.h"
#include "Shared/uuid.h"

namespace gfx {
namespace GL {

class EglContext;

struct EglDeviceInfo {
  EGLDeviceEXT device = nullptr;
  omnisci::UUID uuid;
  EGLAttrib cuda_handle = INTPTR_MIN;
  EGLDisplay display = EGL_NO_DISPLAY;
  EGLConfig config = (EGLConfig)0;
  EGLSurface surface = EGL_NO_SURFACE;
  EGLContext context = EGL_NO_CONTEXT;
  DeviceLimits limits;
  DeviceVendor device_vendor;
};

// Return true if external memory extension is available allowing UUID support
using EglOnFirstDeviceCB = std::function<void()>;

class EglPlatform : boost::noncopyable {
 public:
  EglPlatform(bool allow_egl_release_thread);
  ~EglPlatform();

 private:
  std::vector<EglDeviceInfo> device_infos_;
  bool allow_egl_release_thread_;

  struct {
    PFNEGLQUERYDEVICESEXTPROC eglQueryDevicesEXT = nullptr;
    PFNEGLGETPLATFORMDISPLAYEXTPROC eglGetPlatformDisplayEXT = nullptr;
    PFNEGLQUERYDEVICEATTRIBEXTPROC eglQueryDeviceAttribEXT = nullptr;
  } extension_funcs_;

  uint32_t getNumGpus() const;
  std::vector<omnisci::UUID> getUUIDs() const;

  DeviceContextUqPtr createDeviceContext(const BaseDriver& driver,
                                         const omnisci::UUID& uuid,
                                         const DeviceId gpu_id);

  // Loop over all the egl devices and create temp contexts for UUID retrieval
  // and cuda device id pairing. The callback function will be called when
  // the first context is active to enable the driver to query extensions
  void enumerateDevices(const OpenGLDriver& driver,
                        EglOnFirstDeviceCB on_first_device_cb);
  bool createEglContext(EglDeviceInfo& device_info, const EGLint config_attribs[]) const;
  void destroyEglContext(EglDeviceInfo& device_info) const;
  void maybeReleaseEglThread() const;

  friend class ::gfx::GL::OpenGLDriver;
  friend class ::gfx::GL::EglContext;
};

}  // namespace GL
}  // namespace gfx
