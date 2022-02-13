#include "GfxDriver/Drivers/GL/egl/EglContext.h"

// glbinding MUST be included before egl
#include <glbinding/Binding.h>

#include <EGL/egl.h>

#include "GfxDriver/Drivers/GL/egl/EglError.h"
#include "Shared/scope.h"

using namespace gl;

namespace gfx {
namespace GL {

EglContext::EglContext(const BaseDriver& driver,
                       EglPlatform& platform,
                       EglDeviceInfo& device_info)
    : OpenGLContext(driver), platform_(platform), device_info_(device_info) {}

EglContext::~EglContext() {
  if (device_info_.context != EGL_NO_CONTEXT) {
    ScopeGuard context_cleanup = [this] { platform_.destroyEglContext(device_info_); };
    // clean up resource
    cleanupResources();
  }
}

}  // namespace GL
}  // namespace gfx
