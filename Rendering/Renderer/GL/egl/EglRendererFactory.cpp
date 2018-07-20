#include "EglRendererFactory.h"
#include "EglGLRenderer.h"
#include "EglGLWindow.h"

namespace Rendering {
namespace GL {
namespace EGL {

std::string EglRendererFactoryImpl::getName() const {
  return "EGL";
}

size_t EglRendererFactoryImpl::getNumGpus() const {
  return _displayMgr.getNumGpus();
}

size_t EglRendererFactoryImpl::getNumGpus(
    const Settings::WindowSettings& settings) const {
  return getNumGpus();
}

WindowShPtr EglRendererFactoryImpl::createWindow(
    const Settings::WindowSettings& settings) {
  // TODO(croot): Do I need to deal with the possibility of multi threading?
  // Do I need to XLockDisplay/XUnlockDisplay? This may need to be taken
  // care of in the window class.

  WindowShPtr windowPtr(new EglGLWindow(settings, _displayMgr));
  return windowPtr;
}

RendererShPtr EglRendererFactoryImpl::createRenderer(
    const Settings::RendererSettings& settings) {
  RendererShPtr rendererPtr(new EglGLRenderer(settings));
  return rendererPtr;
}

}  // namespace EGL
}  // namespace GL
}  // namespace Rendering
