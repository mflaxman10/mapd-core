#ifndef GFXDRIVER_GL_EGL_EGLPLATFORM_H_
#define GFXDRIVER_GL_EGL_EGLPLATFORM_H_

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include "../../../Settings/WindowSettings.h"
#include "../OpenGLDriver.h"
#include "EglDisplayManager.h"
#include "Types.h"

namespace GfxDriver {
namespace GL {

struct EglDeviceInfo {
  bool supportsDeviceEnumeration;

  EglDeviceInfo();
  uint32_t numDevices() const;
  std::vector<EGLDeviceEXT> eglDevices;
};

class EglPlatform {
 public:
  EglPlatform();
  ~EglPlatform();

  EglPlatform(const EglPlatform&) = delete;
  EglPlatform& operator=(const EglPlatform&) = delete;

 private:
  EglDisplayManagerUqPtr _displayMgrPtr;
  EglDeviceInfoShPtr _deviceInfoPtr;

  MajorMinorPair _eglApiVersion;
  MajorMinorPair _openglApiVersion;
  uint32_t _deviceCreateCount;

  EGLContext _initContext;
  EGLDisplay _initDisplay;

  uint32_t _getNumGpus() const;
  MajorMinorPair _getOpenGLVersion() const;

  DeviceContextShPtr _createDeviceContext(
      const BaseDriverShPtr prnt,
      const Settings::WindowSettings& windowSettings,
      const Settings::RendererSettings& rendererSettings);

  // Create and activate a temporary EglContext for use in querying OpenGL
  void _createInitContext(uint32_t startGpu);

  // Destroy the temporary context
  void _destroyInitContext();

  friend class ::GfxDriver::GL::OpenGLDriver;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_EGL_EGLPLATFORM_H_
