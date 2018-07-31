#include "GlxGLRenderer.h"
#include <GL/glx.h>
#include <glbinding/Binding.h>
#include <glbinding/gl/functions.h>
#include <glog/logging.h>
#include "GlxGLWindow.h"
#include "GlxUtils.h"

namespace Rendering {

using Settings::IntConstant;
using Settings::IntSetting;

namespace GL {
namespace GLX {

void makeWindowAndContextCurrent(const Rendering::Window* window,
                                 const X11DisplayShPtr& xDisplayPtr,
                                 const GLXContext& glxContext) {
  const GlxGLWindow* win = dynamic_cast<const GlxGLWindow*>(window);
  CHECK(win);

  CHECK(xDisplayPtr != nullptr);

  auto xDrawable = win->getXDrawable();
  CHECK(xDrawable != 0);

  glXMakeCurrent(xDisplayPtr.get(), xDrawable, glxContext);
}

static int freeGLXFBConfig(ContextConfig* ptr) {
  auto glxconfig = reinterpret_cast<GLXFBConfig*>(ptr);
  return XFree(glxconfig);
}

GlxGLRenderer::GlxGLRenderer(const RendererSettings& settings)
    : GLRenderer(settings)
    , _glxContext(0)
    , _dpyConnection(nullptr, -1)
    , _fbConfigPtr(nullptr, freeGLXFBConfig) {}

GlxGLRenderer::~GlxGLRenderer() {
  if (_glxContext) {
    CHECK(_dpyConnection.first != nullptr);

    // cleanup any resources
    _cleanupResources();

    glXDestroyContext(_dpyConnection.first.get(),
                      reinterpret_cast<GLXContext>(_glxContext));
  }
}

void GlxGLRenderer::_makeActiveOnCurrentThreadImpl() {
  CHECK(_dpyConnection.first && _glxContext);
  makeWindowAndContextCurrent(
      _windowPtr.get(), _dpyConnection.first, reinterpret_cast<GLXContext>(_glxContext));
  ::glbinding::Binding::useCurrentContext();
}

void GlxGLRenderer::_makeInactiveImpl() {
  CHECK(_dpyConnection.first != nullptr);
  glXMakeCurrent(_dpyConnection.first.get(), None, nullptr);
}

glbinding::ContextHandle GlxGLRenderer::getGLXContext() const {
  return _glxContext;
}

X11DisplayShPtr GlxGLRenderer::getXDisplayPtr() const {
  return _dpyConnection.first;
}

int GlxGLRenderer::getXScreenId() const {
  return _dpyConnection.second;
}

/** for CROOT testing **/
FbConfigShPtr GlxGLRenderer::getFbConfigPtr() const {
  return _fbConfigPtr;
}

void GlxGLRenderer::_initXDisplay(const GlxGLWindow* window) {
  CHECK(_dpyConnection.first == nullptr);

  _dpyConnection.first = window->getXDisplayPtr();
  _dpyConnection.second = window->getXScreenId();

  RUNTIME_EX_ASSERT(_dpyConnection.first, "GlxGLRenderer: Cannot connect to X server.");
}

FbConfigShPtr GlxGLRenderer::_chooseFbConfig(const GlxGLWindow* window) {
  CHECK(_dpyConnection.first != nullptr);
  Display* dpy = _dpyConnection.first.get();
  const int screen = _dpyConnection.second;

  int major, minor;
  glXQueryVersion(dpy, &major, &minor);
  RUNTIME_EX_ASSERT((major == 1 && minor >= 3) ||
                        supportsGlxExtension(dpy, screen, "GLX_SGIX_fbconfig"),
                    "Error: GlxGLRenderer: GLX framebuffer config support required!");

  std::vector<int> attributes;

  // TODO(croot): retrieve render type from settings or argument

  const IntConstant drawableType =
      window->getIntSettingAsConstant(IntSetting::DRAWABLE_TYPE);

  // set up attributes for the color and ancillary buffers
  appendFbBufferAttrs(this, drawableType, _settings, attributes);

  // the attribute list needs to always end with None
  attributes.push_back(None);

  // backoff list? See: Equalizer:src/eq/glx/Window.cpp, lines: 289-302

  int nConfigs = 0;

  // make a unique ptr to the config ptrs created in the above chooseFBConfig() call
  // to ensure it gets freed at all possible return locations.
  FbConfigShPtr fbConfigPtr;
  if (major == 1 && minor >= 3) {
    fbConfigPtr.reset(reinterpret_cast<ContextConfig*>(
                          glXChooseFBConfig(dpy, screen, &attributes[0], &nConfigs)),
                      freeGLXFBConfig);
  } else {
    const std::string funcName = "glXChooseFBConfigSGIX";
    PFNGLXCHOOSEFBCONFIGSGIXPROC glXChooseFBConfigSGIX =
        (PFNGLXCHOOSEFBCONFIGSGIXPROC)glXGetProcAddress(
            reinterpret_cast<const GLubyte*>(funcName.c_str()));
    CHECK(glXChooseFBConfigSGIX);
    fbConfigPtr.reset(reinterpret_cast<ContextConfig*>(
                          glXChooseFBConfigSGIX(dpy, screen, &attributes[0], &nConfigs)),
                      freeGLXFBConfig);
  }

  // if couldn't find configs, remove backoff attrs 1 by 1, looking for configs that may
  // work See: Equalizer:src/eq/glx/Window.cpp, lines: 312-324

  RUNTIME_EX_ASSERT(nConfigs != 0,
                    "Error: GlxGLRenderer: cannot find a framebuffer configuration "
                    "matching the window settings supplied.");

  return fbConfigPtr;
}

void GlxGLRenderer::initializeGL() {
  CHECK(!isInitialized());

  Window* window = _windowPtr.get();
  CHECK(window);
  GlxGLWindow* glxWindow = dynamic_cast<GlxGLWindow*>(window);
  CHECK(glxWindow);

  _initXDisplay(glxWindow);

  _fbConfigPtr = _chooseFbConfig(glxWindow);

  Display* dpy = _dpyConnection.first.get();

  CHECK(_fbConfigPtr != nullptr);
  auto fbConfig = reinterpret_cast<GLXFBConfig*>(_fbConfigPtr.get());

  // now create the GLX context
  // TODO(croot): deal with context sharing appropriately ....
  GLXContext shCtx = 0;
  // if (_parentWindowPtr->hasParent()) {
  //   const GlxGLWindow* prntGlxWindow = dynamic_cast<const GlxGLWindow*>(_prnt.get());
  //   RUNTIME_EX_ASSERT(prntGlxWindow != nullptr,
  //                     "Error: GlxGLWindow: Cannot create shared GLX context. Parent
  //                     window is not a GLX window.");
  //   shCtx = prntGlxWindow->getGLXContext();
  // }

  int renderType = GLX_RGBA_TYPE;

  IntConstant drawableType =
      glxWindow->getIntSettingAsConstant(IntSetting::DRAWABLE_TYPE);
  IntConstant colorType = _settings.getIntSettingAsConstant(IntSetting::BITS_RGBA);
  if (drawableType == IntConstant::PBUFFER &&
      (colorType == IntConstant::RGBA16F || colorType == IntConstant::RGBA32F)) {
#ifdef GLX_RGBA_FLOAT_TYPE_ARB
    renderType = GLX_RGBA_FLOAT_TYPE_ARB;
#else
    renderType = GLX_RGBA_FLOAT_TYPE;
#endif  // GLX_RGBA_FLOAT_TYPE_ARB
  }

  GLXContext glxContext = 0;

  bool useCoreProfile = isSettingActive(_settings, IntSetting::USE_CORE_PROFILE, true);

  const std::string funcName = "glXCreateContextAttribsARB";
  PFNGLXCREATECONTEXTATTRIBSARBPROC glXCreateContextAttribsARB =
      (PFNGLXCREATECONTEXTATTRIBSARBPROC)glXGetProcAddress(
          reinterpret_cast<const GLubyte*>(funcName.c_str()));
  if (glXCreateContextAttribsARB && useCoreProfile) {
    LOG(INFO) << "Renderer Setting: " << IntSetting::USE_CORE_PROFILE << ": True.";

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
        // create a temporary context to get gl info
        GLXContext tmpCtx =
            glXCreateContextAttribsARB(dpy, fbConfig[0], shCtx, True, NULL);

        GLRenderer* currRenderer = GLRenderer::getCurrentThreadRenderer();

        // TODO(croot): should we check for the current bound context and set it back
        // to the original when we're done?
        makeWindowAndContextCurrent(window, _dpyConnection.first, tmpCtx);
        glbinding::Binding::initialize(false);
        glbinding::Binding::useCurrentContext();

        const char* glVersion =
            (const char*)gl::glGetString(static_cast<gl::GLenum>(GL_VERSION));
        if (glVersion) {
          // TODO(croot): store the max glVersion somewhere?
          sscanf(glVersion, "%d.%d", &majorVersion, &minorVersion);

          // TODO(croo): check that the previous sscanf
          // always gets
          // an appropriate major and minor
        }

        glbinding::Binding::releaseCurrentContext();

        // TODO(croot): should we set back to whatever the current context
        // was prior to this code? Not sure that's necessary because
        // we set this soon to be build context current upon building
        _makeInactiveImpl();
        if (currRenderer) {
          currRenderer->makeInactive();
        }

        glXDestroyContext(dpy, tmpCtx);
      } break;
    }

    LOG(INFO) << "Renderer Setting: <" << IntSetting::OPENGL_MAJOR << ">.<"
              << IntSetting::OPENGL_MINOR << ">: " << majorVersion << "." << minorVersion
              << ".";
    std::vector<int> ctxAttributes = {
        GLX_CONTEXT_MAJOR_VERSION_ARB,
        majorVersion,
        GLX_CONTEXT_MINOR_VERSION_ARB,
        minorVersion,
        GLX_RENDER_TYPE,
        renderType,
        GLX_CONTEXT_PROFILE_MASK_ARB,
        GLX_CONTEXT_CORE_PROFILE_BIT_ARB,
        None  // always end attribute lists with this
    };

    glxContext =
        glXCreateContextAttribsARB(dpy, fbConfig[0], shCtx, True, &ctxAttributes[0]);
  } else {
    int major, minor;
    glXQueryVersion(dpy, &major, &minor);
    if (major == 1 && minor >= 3) {
      const std::string funcName = "glXCreateNewContext";
      PFNGLXCREATENEWCONTEXTPROC glXCreateNewContext =
          (PFNGLXCREATENEWCONTEXTPROC)glXGetProcAddress(
              reinterpret_cast<const GLubyte*>(funcName.c_str()));
      CHECK(glXCreateNewContext);
      glxContext = glXCreateNewContext(dpy, fbConfig[0], renderType, shCtx, True);
    } else {
      const std::string funcName = "glXCreateContextWithConfigSGIX";
      PFNGLXCREATECONTEXTWITHCONFIGSGIXPROC glXCreateContextWithConfigSGIX =
          (PFNGLXCREATECONTEXTWITHCONFIGSGIXPROC)glXGetProcAddress(
              reinterpret_cast<const GLubyte*>(funcName.c_str()));
      CHECK(glXCreateContextWithConfigSGIX);
      glxContext =
          glXCreateContextWithConfigSGIX(dpy, fbConfig[0], renderType, shCtx, True);
    }
  }

  // Equalizer does an extra check for darwin if glxContext
  // is undefined at this point.
  // See Equalizer:src/eq/glx/window.cpp, lines 395-428, and
  // references a bug
  // report here:
  // http://xquartz.macosforge.org/trac/ticket/466
  // TODO(croot): verify whether this error still exists

  RUNTIME_EX_ASSERT(glxContext != 0, "Error: GlxGLRenderer: Context creation failed.");

  _glxContext = reinterpret_cast<glbinding::ContextHandle>(glxContext);

  _initGLLoader();
}

bool GlxGLRenderer::_verifyWindowIsAttachable(const WindowShPtr window) {
  // GlxGLWindow* window = dynamic_cast<GlxGLWindow*>(windowPtr.get());
  return (window != nullptr && dynamic_cast<const GlxGLWindow*>(window.get()) != nullptr);
}

}  // namespace GLX
}  // namespace GL
}  // namespace Rendering
