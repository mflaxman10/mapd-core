#include "RendererFactory.h"
#include "Window.h"
#include "Renderer.h"
#include "Settings/WindowSettings.h"
#include "Settings/RendererSettings.h"

#ifdef MAPDGL
#include "Renderer/GL/GLRenderer.h"
#include "Renderer/GL/GLResourceManager.h"
#endif

#ifdef MAPDGL_GLX
#include "Renderer/GL/glx/X11RendererFactory.h"
#elif MAPDGL_EGL
#include "Renderer/GL/egl/EglRendererFactory.h"
#endif  // MAPDGL_GLX

namespace Rendering {

using Settings::WindowSettings;
using Settings::RendererSettings;

// store the main thread id for comparison as RendererFactory() instances
// must be created on the main thread
const std::thread::id RendererFactory::_mainThread = std::this_thread::get_id();

RendererFactory::RendererFactory() : _implPtr(nullptr) {
  if (std::this_thread::get_id() != _mainThread) {
    THROW_RUNTIME_EX("A RendererFactory instance can only be created on the main thread");
  }

#ifdef MAPDGL_GLX
  _implPtr.reset(new Rendering::GL::GLX::X11RendererFactoryImpl());
#elif MAPDGL_EGL
  _implPtr.reset(new Rendering::GL::EGL::EglRendererFactoryImpl());
#endif  // MAPDGL_GLX
}

RendererFactory::~RendererFactory() {
}

size_t RendererFactory::getNumGpus() const {
  CHECK(_implPtr != nullptr);
  return _implPtr->getNumGpus();
}

size_t RendererFactory::getNumGpus(const Settings::WindowSettings& settings) const {
  CHECK(_implPtr != nullptr);
  return _implPtr->getNumGpus(settings);
}

RendererShPtr RendererFactory::createRenderer(const WindowSettings& windowSettings,
                                              const RendererSettings& rendererSettings,
                                              ShaderCompiler::LibraryShPtr shaderLibrary) {
  CHECK(_implPtr != nullptr);
  WindowShPtr windowPtr = _implPtr->createWindow(windowSettings);
  RendererShPtr rendererPtr = _implPtr->createRenderer(rendererSettings);

#ifdef MAPDGL
  if (rendererPtr->isGLRenderer()) {
    GL::GLRenderer* glRenderer = dynamic_cast<GL::GLRenderer*>(rendererPtr.get());
    GL::GLResourceManagerShPtr rsrcMgr(new GL::GLResourceManager(rendererPtr));
    // TODO(scb) make shared won't work due to the protected contructor. Need to do more
    // API surface area work to fix this without exposing ResourceMgr ctor to strangers
    // from the outside.
    //GL::GLResourceManagerShPtr rsrcMgr = std::make_shared<GL::GLResourceManager>(rendererPtr);
    glRenderer->setResourceManager(rsrcMgr);
    glRenderer->setShaderLibrary(shaderLibrary);
  }
#endif  // MAPDGL

  rendererPtr->attachWindow(windowPtr);
  windowPtr->attachRenderer(rendererPtr);

  return rendererPtr;
}

}  // namespace Rendering
