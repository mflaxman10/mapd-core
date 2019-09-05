#include "GfxDriver/Drivers/GL/egl/EglContext.h"

// glbinding MUST be included before egl
#include <glbinding/Binding.h>

#include <EGL/egl.h>

#include "GfxDriver/Drivers/GL/egl/EglError.h"

using namespace gl;

namespace GfxDriver {
namespace GL {

EglContext::EglContext(const BaseDriver& driver,
                       const RendererSettings& settings,
                       EglPlatform& platform,
                       EglDeviceInfo& device_info)
    : OpenGLContext(driver, settings), platform_(platform), device_info_(device_info) {}

EglContext::~EglContext() {
  if (device_info_.context != EGL_NO_CONTEXT) {
    // clean up resources
    _cleanupResources();
    platform_.destroyEglContext(device_info_);
  }
}

void EglContext::makeActiveOnCurrentThreadImpl() {
  CHECK(device_info_.context);
  CHECK_EGL_ERROR(eglMakeCurrent(device_info_.display,
                                 device_info_.surface,
                                 device_info_.surface,
                                 device_info_.context));

  ::glbinding::Binding::useCurrentContext();
}

void EglContext::makeInactiveImpl() {
  CHECK_EGL_ERROR(eglMakeCurrent(
      device_info_.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
}

}  // namespace GL
}  // namespace GfxDriver
