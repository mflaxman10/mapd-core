#ifndef RENDERING_GL_EGL_EGLDISPLAYMANAGER_H_
#define RENDERING_GL_EGL_EGLDISPLAYMANAGER_H_

#include <EGL/egl.h>
#include <map>
#include "Types.h"

namespace Rendering {
namespace GL {
namespace EGL {

class EglDisplay {
 public:
  EglDisplay(EGLDisplay& eglDpy);
  ~EglDisplay();

  EGLDisplay getEGLDisplay();

 private:
  EGLDisplay _dpy;
};

class EglDisplayManager {
 public:
  EglDisplayManager();
  ~EglDisplayManager();

  int32_t getNumGpus() const;
  EglDisplayShPtr connectToDisplay(int32_t deviceNum);

 private:
  typedef std::pair<int, int> MajorMinorPair;
  typedef std::pair<EglDisplayWkPtr, MajorMinorPair> DisplayVersionPair;
  typedef std::map<int32_t, DisplayVersionPair> OpenDisplayMap;

  OpenDisplayMap _openedDisplayMap;
};

}  // namespace EGL
}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_EGL_EGLDISPLAYMANAGER_H_
