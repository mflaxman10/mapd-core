#ifndef GFXDRIVER_GL_EGL_EGLWINDOW_H_
#define GFXDRIVER_GL_EGL_EGLWINDOW_H_

#include <EGL/egl.h>

#include "../../../Settings/WindowSettings.h"
#include "../../../Types.h"
#include "Types.h"

namespace GfxDriver {
namespace GL {

/**
 * EglWindow bundles together the EglDisplay, EglConfig, and EglSurface
 * required for creating and using an EglContext (required even for headless
 * rendering). This does not support rendering to an actual Window. If / when
 * we decide to do that we'll need to abstract out an API that makes sense
 * for both OpenGL and Vulkan's Window System Interface. Keeping the current
 * OpenGL driver implementation as low as possible in the API structure allows
 * for clean implemenation of Vulkan headless rendering which doesn't require
 * a Window System. While it's possible to fold this directly into the
 * EglDeviceContext wrapper class as there is always a unique EglWindow per
 * context, packing it into a separate Window more cleanly divides the truly
 * platform specific components from the OpenGL context / Gpu.
 * */

class EglWindow {
 public:
  explicit EglWindow(const Settings::WindowSettings& windowSettings,
                     EglDisplayManager* displayMgr,
                     const DeviceId gpuId);
  ~EglWindow();

  EglDisplayShPtr getEGLDisplayPtr() const { return _dpyPtr; }
  EGLDisplay getEGLDisplay() const;
  EGLSurface getEGLSurface() const { return _eglSurface; }
  EGLConfig getEGLConfig() const { return _eglCfg; }

  EglWindow() = delete;

 private:
  void _initEGLDisplay(EglDisplayManager* displayMgr, DeviceId gpuId);
  void _chooseEGLConfig();
  void _initSurface();

  bool _initialized;
  Settings::WindowSettings _windowSettings;
  EglContextWkPtr _eglCtxPtr;

  EglDisplayShPtr _dpyPtr;
  EGLSurface _eglSurface;
  EGLConfig _eglCfg;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_EGL_EGLWINDOW_H_
