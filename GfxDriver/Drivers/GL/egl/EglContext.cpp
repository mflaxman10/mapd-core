#include <glbinding/Binding.h>
#include <glbinding/gl/functions.h>

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include "../MapDGL.h"
#include "EglContext.h"
#include "EglDisplayManager.h"
#include "EglError.h"
#include "EglWindow.h"

using namespace gl;

namespace GfxDriver {

using Settings::IntConstant;
using Settings::IntSetting;

namespace GL {

EglContext::EglContext(const BaseDriver& driver,
                       const RendererSettings& settings,
                       const DeviceId gpuId)
    : OpenGLContext(driver, settings), _eglContext(EGL_NO_CONTEXT), _gpuId(gpuId) {}

EglContext::~EglContext() {
  if (_eglContext) {
    CHECK(_eglWindowPtr != nullptr);

    // cleanup any resources
    _cleanupResources();

    EGLBoolean rtn = MAPD_CHECK_EGL_ERROR(
        eglDestroyContext(_eglWindowPtr->getEGLDisplay(), _eglContext));
    RUNTIME_EX_ASSERT(rtn == EGL_TRUE, "EGL error trying to destroy context.");
  }
}

void EglContext::_makeActiveOnCurrentThreadImpl() {
  CHECK(_eglWindowPtr && _eglContext);
  MAPD_CHECK_EGL_ERROR(eglMakeCurrent(_eglWindowPtr->getEGLDisplay(),
                                      _eglWindowPtr->getEGLSurface(),
                                      _eglWindowPtr->getEGLSurface(),
                                      _eglContext));

  ::glbinding::Binding::useCurrentContext();
}

void EglContext::_makeInactiveImpl() {
  CHECK(_eglWindowPtr);
  MAPD_CHECK_EGL_ERROR(eglMakeCurrent(
      _eglWindowPtr->getEGLDisplay(), EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
}

void EglContext::_createContext(EglWindowShPtr windowPtr,
                                const MajorMinorPair& eglVersion,
                                const MajorMinorPair& glVersion) {
  RUNTIME_EX_ASSERT(windowPtr != nullptr,
                    "windowPtr is NULL when attempting to create an EglContext");
  _eglWindowPtr = windowPtr;

  std::vector<int> attributes;
  if (eglVersion.second < 5) {  // egl 1.4
    attributes.push_back(EGL_CONTEXT_MAJOR_VERSION_KHR);
    attributes.push_back(glVersion.first);
    attributes.push_back(EGL_CONTEXT_MINOR_VERSION_KHR);
    attributes.push_back(glVersion.second);
  } else {
    attributes.push_back(EGL_CONTEXT_MAJOR_VERSION);
    attributes.push_back(glVersion.first);
    attributes.push_back(EGL_CONTEXT_MINOR_VERSION);
    attributes.push_back(glVersion.second);
  }

  // close the attribute list
  attributes.push_back(EGL_NONE);

  EGLDisplay dpy = _eglWindowPtr->getEGLDisplay();
  RUNTIME_EX_ASSERT(dpy != EGL_NO_DISPLAY,
                    "Attempted to create EGLContext when EGLDisplay is not initialized");
  EGLConfig cfg = _eglWindowPtr->getEGLConfig();
  RUNTIME_EX_ASSERT(cfg != nullptr, "Attempted to create EGLContext with NULL EGLConfig");

  eglBindAPI(EGL_OPENGL_API);
  _eglContext =
      MAPD_CHECK_EGL_ERROR(eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, attributes.data()));

  RUNTIME_EX_ASSERT(_eglContext != EGL_NO_CONTEXT,
                    "Error: EglContext: Context creation failed.");

  // Initialize the new context with the loader
  ::glbinding::Binding::initialize(eglGetProcAddress, false);
}

}  // namespace GL
}  // namespace GfxDriver
