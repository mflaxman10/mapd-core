#ifndef GFXDRIVER_GL_EGL_EGLDISPLAYMANAGER_H_
#define GFXDRIVER_GL_EGL_EGLDISPLAYMANAGER_H_

#include <EGL/egl.h>

#include "../Types.h"
#include "Types.h"

#include <map>

namespace GfxDriver {
namespace GL {

class EglDisplay {
 public:
  EglDisplay(EGLDisplay& eglDpy);
  ~EglDisplay();

  EGLDisplay getEGLDisplay() const;

 private:
  EGLDisplay _dpy;
};

class EglDisplayManager {
 public:
  explicit EglDisplayManager(EglDeviceInfoShPtr deviceInfoPtr);
  ~EglDisplayManager();

  EglDisplayShPtr connectToDisplay(uint32_t deviceNum);

  EglDisplayManager() = delete;
  EglDisplayManager(const EglDisplayManager&) = delete;
  EglDisplayManager& operator=(const EglDisplayManager&) = delete;

 private:
  using DisplayVersionPair = std::pair<EglDisplayWkPtr, MajorMinorPair>;
  using OpenDisplayMap = std::map<uint32_t, DisplayVersionPair>;

  OpenDisplayMap _openedDisplayMap;
  EglDeviceInfoShPtr _deviceInfoPtr;

  EGLDisplay _getEGLDisplayFromDevice(uint32_t);
  EglDisplayShPtr _openEGLDisplay(uint32_t deviceNum,
                                  int& eglMajorVersion,
                                  int& eglMinorVersion);

  friend class EglPlatform;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_EGLDISPLAYMANAGER_H_
