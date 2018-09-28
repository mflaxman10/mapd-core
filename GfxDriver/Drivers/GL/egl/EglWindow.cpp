#include "EglWindow.h"
#include "../../../Settings/Types.h"
#include "../../../Types.h"
#include "EglDisplayManager.h"
#include "EglError.h"

#include <string>

namespace GfxDriver {

using Settings::IntConstant;
using Settings::IntSetting;
using Settings::StrSetting;

namespace GL {

static void appendFbAttrs(const Settings::BaseSettings& settings,
                          std::vector<int>& attributes);

EglWindow::EglWindow(const Settings::WindowSettings& windowSettings,
                     EglDisplayManager* displayMgr,
                     const DeviceId gpuId)
    : _initialized(false)
    , _windowSettings(windowSettings)
    , _dpyPtr(nullptr)
    , _eglSurface(EGL_NO_SURFACE)
    , _eglCfg(nullptr) {
  _initEGLDisplay(displayMgr, gpuId);
  _chooseEGLConfig();
  _initSurface();
}

EglWindow::~EglWindow() {
  if (_eglSurface && _dpyPtr) {
    eglDestroySurface(_dpyPtr->getEGLDisplay(), _eglSurface);
    _eglSurface = EGL_NO_SURFACE;
  }
  _dpyPtr = nullptr;
}

EGLDisplay EglWindow::getEGLDisplay() const {
  if (_dpyPtr) {
    return _dpyPtr->getEGLDisplay();
  } else {
    return EGL_NO_DISPLAY;
  }
}

void EglWindow::_initEGLDisplay(EglDisplayManager* displayMgr, DeviceId gpuId) {
  _dpyPtr = displayMgr->connectToDisplay(gpuId);
  RUNTIME_EX_ASSERT(_dpyPtr,
                    "EglWindow: Cannot connect to device " + std::to_string(gpuId));
}

void EglWindow::_chooseEGLConfig() {
  CHECK(_dpyPtr != nullptr);
  EGLDisplay dpy = _dpyPtr->getEGLDisplay();

  std::vector<int> attributes;

  // only supporting opengl
  attributes.push_back(EGL_RENDERABLE_TYPE);
  attributes.push_back(EGL_OPENGL_BIT);

  // Pbuffer surfaces only
  attributes.push_back(EGL_SURFACE_TYPE);
  attributes.push_back(EGL_PBUFFER_BIT);

  // handles setting up attributes for the color and ancillary buffers
  appendFbAttrs(_windowSettings, attributes);

  // the attribute list needs to always end with None
  attributes.push_back(EGL_NONE);

  int numCfgs;
  EGLBoolean rtn = MAPD_CHECK_EGL_ERROR(
      eglChooseConfig(dpy, attributes.data(), &_eglCfg, 1, &numCfgs));

  RUNTIME_EX_ASSERT(rtn == EGL_TRUE && numCfgs > 0,
                    "Error trying to choose an EGL config for window.");
}

void EglWindow::_initSurface() {
  CHECK(_dpyPtr != nullptr);
  EGLDisplay dpy = _dpyPtr->getEGLDisplay();
  std::vector<int> attributes;

  // Create the drawing surface which is always a pbuffer (headless rendering).
  // This is the only drawable surface we use and this greatly simplifies the
  // API for now.

  // TODO(scb): this defaults to 1k x 1k in QueryRenderer. Does it actually matter
  // what we set these to? Can it be 1x1 for startup?
  int32_t w = _windowSettings.getIntSetting(IntSetting::WIDTH);
  int32_t h = _windowSettings.getIntSetting(IntSetting::HEIGHT);

  attributes.push_back(EGL_WIDTH);
  attributes.push_back(w);
  attributes.push_back(EGL_HEIGHT);
  attributes.push_back(h);

  attributes.push_back(EGL_NONE);

  _eglSurface =
      MAPD_CHECK_EGL_ERROR(eglCreatePbufferSurface(dpy, _eglCfg, attributes.data()));
}

void appendFbAttrs(const Settings::BaseSettings& settings, std::vector<int>& attributes) {
  // Check for special framebuffer configurations and add the appropiate
  // attributes for choosing an fb config

  // Setup the color profile

  // for now, all buffers will use an RGB color buffer. Perhaps we'll support a luminance
  // buffer at some point

  attributes.push_back(EGL_COLOR_BUFFER_TYPE);
  attributes.push_back(EGL_RGB_BUFFER);

  int32_t colorSize =
      settings.getIntSetting(IntSetting::BITS_RGBA);  // number of bits per color channel
  IntConstant colorConstant = Settings::convertToIntConstant(colorSize);
  if (colorConstant != IntConstant::OFF) {
    switch (colorConstant) {
      case IntConstant::RGBA16F:
      case IntConstant::RGBA32F:
        // TODO(croot): Would we use a Luminance buffer here?
        THROW_RUNTIME_EX("EGL float framebuffers are not currently supported.");
        colorSize = (colorConstant == IntConstant::RGBA16F ? 16 : 32);
        break;
      case IntConstant::DEFAULT:
      case IntConstant::AUTO:
      case IntConstant::ON:
        colorSize = 8;
        break;
      default:
        break;
    }

    RUNTIME_EX_ASSERT(colorSize > 0,
                      "EGL Setting: " + std::to_string(colorSize) +
                          " is an invalid value for the BITS_RGBA setting");

    attributes.push_back(EGL_RED_SIZE);
    attributes.push_back(colorSize);
    attributes.push_back(EGL_GREEN_SIZE);
    attributes.push_back(colorSize);
    attributes.push_back(EGL_BLUE_SIZE);
    attributes.push_back(colorSize);

    LOG(INFO) << "EGL Setting: " << IntSetting::BITS_RGBA << " = " << colorSize << ".";

    // number of bits in the alpha channel. Expose this in settings info?
    int32_t alphaSize = settings.getIntSetting(IntSetting::BITS_ALPHA);
    IntConstant alphaConstant = Settings::convertToIntConstant(alphaSize);
    switch (alphaConstant) {
      case IntConstant::OFF:
        break;

      case IntConstant::DEFAULT:
      case IntConstant::AUTO:
      case IntConstant::UNDEFINED:
      case IntConstant::ON:
        alphaSize = colorSize;  // do not break. Let pass thru
      default:
        if (alphaSize < 0) {
          LOG(WARNING) << "EGL Setting: " << alphaSize
                       << " is an invalid value for BITS_ALPHA setting. Using "
                       << colorSize << ".";
          alphaSize = colorSize;
        }
        attributes.push_back(EGL_ALPHA_SIZE);
        attributes.push_back(alphaSize);

        LOG(INFO) << "EGL Setting: " << IntSetting::BITS_ALPHA << " = " << alphaSize
                  << ".";
        break;
    }
  }

  // Number of bits in the depth channel.
  int32_t depthSize = settings.getIntSetting(IntSetting::BITS_DEPTH);
  IntConstant depthConstant = Settings::convertToIntConstant(depthSize);
  if (depthSize > 0 || depthConstant == IntConstant::AUTO) {
    if (depthConstant == IntConstant::AUTO || depthConstant == IntConstant::ON) {
      depthSize = 1;  // TODO(croot): expose a default depth size
    }
    attributes.push_back(EGL_DEPTH_SIZE);
    attributes.push_back(depthSize);
    LOG(INFO) << "EGL Setting: " << IntSetting::BITS_DEPTH << " = " << depthSize << ".";
  }

  // number of bits in the stencil channel
  int32_t stencilSize = settings.getIntSetting(IntSetting::BITS_STENCIL);
  IntConstant stencilConstant = Settings::convertToIntConstant(stencilSize);
  if (stencilSize > 0 || stencilConstant == IntConstant::AUTO) {
    if (stencilConstant == IntConstant::AUTO || stencilConstant == IntConstant::ON) {
      stencilSize = 1;  // TODO(croot): expose a default stencil size
    }
    attributes.push_back(EGL_STENCIL_SIZE);
    attributes.push_back(stencilSize);  // TODO(croot): expose a default stencil size
    LOG(INFO) << "EGL Setting: " << IntSetting::BITS_STENCIL << " = " << stencilSize
              << ".";
  }

  // handle accum buffer
  int32_t accumSize = settings.getIntSetting(IntSetting::BITS_ACCUM_RGBA);
  IntConstant accumConstant = Settings::convertToIntConstant(accumSize);

  int32_t accumAlphaSize = settings.getIntSetting(IntSetting::BITS_ACCUM_ALPHA);
  // IntConstant accumAlphaConstant = Settings::convertToIntConstant(accumAlphaSize);

  if (accumSize > 0 || accumConstant == IntConstant::AUTO) {
    THROW_RUNTIME_EX("EGL accumulation buffers are not currently supported.");
  } else if (accumAlphaSize > 0) {
    THROW_RUNTIME_EX("EGL accumulation buffers are not currently supported.");
  }

  // handle multi-sampling
  int32_t sampleSize = settings.getIntSetting(IntSetting::NUM_SAMPLES_PER_PIXEL);
  IntConstant sampleConstant = Settings::convertToIntConstant(sampleSize);
  if (sampleSize > 0 || sampleConstant == IntConstant::AUTO) {
    if (sampleConstant == IntConstant::AUTO || sampleConstant == IntConstant::ON) {
      sampleSize = 1;  // TODO(croot): expose a default stencil size
    }
    attributes.push_back(EGL_SAMPLE_BUFFERS);
    attributes.push_back(1);
    attributes.push_back(EGL_SAMPLES);
    attributes.push_back(sampleSize);

    LOG(INFO) << "EGL Setting: " << IntSetting::NUM_SAMPLES_PER_PIXEL << " = "
              << sampleSize << ".";
  }
}

}  // namespace GL
}  // namespace GfxDriver
