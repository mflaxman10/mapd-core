#include <glbinding/Binding.h>

#include <glbinding/gl/functions.h>
#include "../MapDGL.h"
#include "EglDisplayManager.h"
#include "EglGLRenderer.h"
#include "EglGLWindow.h"
#include "MapDEGL.h"

using namespace gl;

namespace Rendering {

using Settings::IntConstant;
using Settings::IntSetting;

namespace GL {
namespace EGL {

void makeWindowAndContextCurrent(const Rendering::Window* window,
                                 const EglDisplayShPtr& dpyPtr,
                                 const EGLContext& eglCtx) {
  const EglGLWindow* win = dynamic_cast<const EglGLWindow*>(window);
  CHECK(win);

  EGLSurface surface = win->getEGLSurface();
  CHECK(surface);

  CHECK(dpyPtr != nullptr);

  // TODO(croot): Should we make the opengl api current this every time this renderer is
  // made current?
  MAPD_CHECK_EGL_ERROR(eglBindAPI(EGL_OPENGL_API));
  MAPD_CHECK_EGL_ERROR(eglMakeCurrent(dpyPtr->getEGLDisplay(), surface, surface, eglCtx));
}

void setupCoreProfileAttributes(std::vector<int>& attributes,
                                bool useCoreProfile,
                                bool useEglExt_KHR) {
  if (useEglExt_KHR) {
    attributes.push_back(EGL_CONTEXT_OPENGL_PROFILE_MASK_KHR);
    if (useCoreProfile) {
      LOG(INFO) << "Renderer Setting: " << IntSetting::USE_CORE_PROFILE << ": True.";
      attributes.push_back(EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT_KHR);
    } else {
      LOG(INFO) << "Renderer Setting: " << IntSetting::USE_CORE_PROFILE << ": False.";
      attributes.push_back(EGL_CONTEXT_OPENGL_COMPATIBILITY_PROFILE_BIT_KHR);
    }
  } else {
    attributes.push_back(EGL_CONTEXT_OPENGL_PROFILE_MASK);
    if (useCoreProfile) {
      LOG(INFO) << "Renderer Setting: " << IntSetting::USE_CORE_PROFILE << ": True.";
      attributes.push_back(EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT);
    } else {
      LOG(INFO) << "Renderer Setting: " << IntSetting::USE_CORE_PROFILE << ": False.";
      attributes.push_back(EGL_CONTEXT_OPENGL_COMPATIBILITY_PROFILE_BIT);
    }
  }
}

EglGLRenderer::EglGLRenderer(const RendererSettings& settings)
    : GLRenderer(settings), _dpyPtr(nullptr), _eglCtx(0) {}

EglGLRenderer::~EglGLRenderer() {
  if (_eglCtx) {
    CHECK(_dpyPtr != nullptr);

    // cleanup any resources
    _cleanupResources();

    EGLBoolean rtn =
        MAPD_CHECK_EGL_ERROR(eglDestroyContext(_dpyPtr->getEGLDisplay(), _eglCtx));
    RUNTIME_EX_ASSERT(rtn == EGL_TRUE, "EGL error trying to destroy context.");
  }
}

void EglGLRenderer::_makeActiveOnCurrentThreadImpl() {
  CHECK(_dpyPtr && _eglCtx);
  makeWindowAndContextCurrent(_windowPtr.get(), _dpyPtr, _eglCtx);
  ::glbinding::Binding::useCurrentContext();
}

void EglGLRenderer::_makeInactiveImpl() {
  CHECK(_dpyPtr);
  MAPD_CHECK_EGL_ERROR(eglMakeCurrent(
      _dpyPtr->getEGLDisplay(), EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
}

void EglGLRenderer::initializeGL() {
  CHECK(!isInitialized());

  Window* window = _windowPtr.get();
  CHECK(window);

  EglGLWindow* eglWindow = dynamic_cast<EglGLWindow*>(window);
  CHECK(eglWindow);

  _initEGLDisplay(eglWindow);

  EGLConfig cfg = _chooseEGLConfig(eglWindow);

  EGLDisplay dpy = _dpyPtr->getEGLDisplay();

  // TODO(croot): do we need to do anything for RGBA16F/RGBA32F settings?
  std::vector<int> attributes;

  // EGL 1.4 and EGL 1.5 handle OpenGL profiles differently. EGL 1.4 requires the
  // EGL_KHR_create_context extension to properly pick the OpenGL core profile. EGL 1.5
  // does not require an extension, but sets different attributes when getting the OpenGL
  // context.
  bool useCoreProfile = isSettingActive(_settings, IntSetting::USE_CORE_PROFILE, true);

  const char* eglVersionStr = eglQueryString(dpy, EGL_VERSION);
  RUNTIME_EX_ASSERT(eglVersionStr, "Failed to get EGL version.");
  uint32_t eglMajorVersion, eglMinorVersion;
  sscanf(eglVersionStr, "%d.%d", &eglMajorVersion, &eglMinorVersion);
  RUNTIME_EX_ASSERT(eglMajorVersion == 1,
                    "EGL version 1.x required. Current major version: " +
                        std::to_string(eglMajorVersion));
  RUNTIME_EX_ASSERT(
      eglMinorVersion > 3,
      "EGL version earlier than 1.4 are not supported. Current EGL version: " +
          std::to_string(eglMajorVersion) + "." + std::to_string(eglMinorVersion));

  // Earlier EGL version supports different attributes
  bool useEglKHR = eglMinorVersion == 4 ? true : false;
  setupCoreProfileAttributes(attributes, useCoreProfile, useEglKHR);

  // make sure we're using the opengl API
  // NOTE: This is set on a per-thread basis.
  // TODO(croot): If we support multiple client-side APIs in
  // the future, we'll need to set this as a per-thread attribute.
  // eglBindAPI needs to be appropriately set for eglGetCurrentContext(),
  // eglGetCurrentDisplay(), eglGetCurrentSurface(), eglCopyBuffers(), eglSwapBuffers(),
  // eglSwapInterval(), eglMakeCurrent(), eglWaitClient(), & eglWaitNative()
  EGLBoolean rtn = MAPD_CHECK_EGL_ERROR(eglBindAPI(EGL_OPENGL_API));
  RUNTIME_EX_ASSERT(rtn == EGL_TRUE, "EGL error trying to use the OpenGL API.");

  // now create the EGL context
  // TODO(croot): deal with context sharing appropriately ....
  EGLContext shCtx = EGL_NO_CONTEXT;
  // if (_parentWindowPtr->hasParent()) {
  //   const GlxGLWindow* prntGlxWindow = dynamic_cast<const GlxGLWindow*>(_prnt.get());
  //   RUNTIME_EX_ASSERT(prntGlxWindow != nullptr,
  //                     "Error: GlxGLWindow: Cannot create shared GLX context. Parent
  //                     window is not a GLX window.");
  //   shCtx = prntGlxWindow->getGLXContext();
  // }

  int32_t majorVersion = 0, minorVersion = 0;

  majorVersion = _settings.getIntSetting(IntSetting::OPENGL_MAJOR);
  IntConstant majorVersionConstant = Settings::convertToIntConstant(majorVersion);

  switch (majorVersionConstant) {
    default:
      if (majorVersion > 0) {
        minorVersion = _settings.getIntSetting(IntSetting::OPENGL_MINOR);
        RUNTIME_EX_ASSERT(minorVersion >= 0,
                          std::to_string(minorVersion) + "is an invalid value for " +
                              Settings::to_string(IntSetting::OPENGL_MINOR) + " when " +
                              Settings::to_string(IntSetting::OPENGL_MAJOR) +
                              "is specified.");

        break;
      }

      // let pass thru
      LOG(WARNING) << "Invalid value for " << IntSetting::OPENGL_MAJOR
                   << ". Using default (highest supported "
                      "version).";

    case IntConstant::UNDEFINED:
    case IntConstant::DEFAULT:
    case IntConstant::AUTO:
    case IntConstant::ON:
    case IntConstant::OFF: {
      // get the latest support GL version. We'll have to create a temporary
      // context to do so and pull the GL version from that.
      std::vector<int> attributes_tmp(attributes);
      attributes_tmp.push_back(EGL_NONE);

      EGLContext tmpCtx = MAPD_CHECK_EGL_ERROR(
          eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, &attributes_tmp[0]));
      // TODO(scb): ContextGuard?
      Renderer* prevRenderer = Renderer::getCurrentThreadRenderer();

      // TODO(croot): should we check for the current bound context and set it back
      // to the original when we're done?
      makeWindowAndContextCurrent(window, _dpyPtr, tmpCtx);
      glbinding::Binding::initialize(false);
      glbinding::Binding::useCurrentContext();

      const char* glVersion = (const char*)MAPD_CHECK_GL_ERROR(glGetString(GL_VERSION));
      if (glVersion) {
        // TODO(croot): store the max glVersion somewhere?
        sscanf(glVersion, "%d.%d", &majorVersion, &minorVersion);

        // TODO(croo): check that the previous sscanf
        // always gets
        // an appropriate major and minor
      }

      glbinding::Binding::releaseCurrentContext();
      MAPD_CHECK_EGL_ERROR(eglDestroyContext(dpy, tmpCtx));

      // TODO(croot): should we set back to whatever the current context
      // was prior to this code? Not sure that's necessary because
      // we set this soon to be build context current upon building
      _makeInactiveImpl();
      if (prevRenderer) {
        prevRenderer->makeInactive();
      }

    } break;
  }

  LOG(INFO) << "Renderer Setting: <" << IntSetting::OPENGL_MAJOR << ">.<"
            << IntSetting::OPENGL_MINOR << ">: " << majorVersion << "." << minorVersion
            << ".";

  if (useEglKHR) {
    attributes.push_back(EGL_CONTEXT_MAJOR_VERSION_KHR);
    attributes.push_back(majorVersion);
    attributes.push_back(EGL_CONTEXT_MINOR_VERSION_KHR);
    attributes.push_back(minorVersion);
  } else {
    attributes.push_back(EGL_CONTEXT_MAJOR_VERSION);
    attributes.push_back(majorVersion);
    attributes.push_back(EGL_CONTEXT_MINOR_VERSION);
    attributes.push_back(minorVersion);
  }

  // always use forward-compatible GL contexts (i.e. deprecate old API)
  // attributes.push_back(EGL_CONTEXT_OPENGL_FORWARD_COMPATIBLE);
  // attributes.push_back(EGL_TRUE);

  // TODO(croot): support robust buffer access? EGL_CONTEXT_OPENGL_ROBUST_ACCESS,
  // GL_ARB_robustness extension (also EGL_CONTEXT_OPENGL_RESET_NOTIFICATION_STRATEGY)

  // close the attribute list
  attributes.push_back(EGL_NONE);

  _eglCtx = MAPD_CHECK_EGL_ERROR(eglCreateContext(dpy, cfg, shCtx, &attributes[0]));

  RUNTIME_EX_ASSERT(_eglCtx != EGL_NO_CONTEXT,
                    "Error: EglGLRenderer: Context creation failed.");

  _initGLLoader();
}

void EglGLRenderer::_initEGLDisplay(const EglGLWindow* primaryWindow) {
  CHECK(_dpyPtr == nullptr);

  _dpyPtr = primaryWindow->getEGLDisplayPtr();

  RUNTIME_EX_ASSERT(_dpyPtr, "EglGLRenderer: Cannot connect to EGL display.");
}

EGLConfig EglGLRenderer::_chooseEGLConfig(const EglGLWindow* window) {
  return window->getEGLConfig();
}

bool EglGLRenderer::_verifyWindowIsAttachable(const WindowShPtr window) {
  return (window != nullptr && dynamic_cast<const EglGLWindow*>(window.get()) != nullptr);
}

}  // namespace EGL
}  // namespace GL
}  // namespace Rendering
