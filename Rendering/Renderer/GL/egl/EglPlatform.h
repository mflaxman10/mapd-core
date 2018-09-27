#ifndef RENDERING_GL_EGL_EGLPLATFORM_H_
#define RENDERING_GL_EGL_EGLPLATFORM_H_

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include "../../../Settings/WindowSettings.h"
#include "../OpenGLDriver.h"
#include "EglDisplayManager.h"
#include "Types.h"

namespace Rendering {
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
      const Settings::WindowSettings& windowSettings,
      const Settings::RendererSettings& rendererSettings);

  // Create and activate a temporary EglContext for use in querying OpenGL
  void _createInitContext();

  // Destroy the temporary context
  void _destroyInitContext();

  friend class ::Rendering::GL::OpenGLDriver;
};

}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_EGL_EGLPLATFORM_H_
