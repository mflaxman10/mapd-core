#include <glbinding/Binding.h>
#include <glbinding/gl/gl.h>

#include "../MapDGL.h"

#include "../../../Settings/RendererSettings.h"
#include "../../../Settings/Types.h"

#include "EglContext.h"
#include "EglDisplayManager.h"
#include "EglError.h"
#include "EglPlatform.h"
#include "EglWindow.h"

#ifdef HAVE_CUDA
#include <cuda.h>
#else
#include <Shared/nocuda.h>
#endif  // HAVE_CUDA

namespace GfxDriver {
namespace GL {

/*
  EglDeviceInfo
*/
EglDeviceInfo::EglDeviceInfo() : supportsDeviceEnumeration(false) {
  static const PFNEGLQUERYDEVICESEXTPROC eglQueryDevicesEXT =
      (PFNEGLQUERYDEVICESEXTPROC)eglGetProcAddress("eglQueryDevicesEXT");
#if HAVE_CUDA
  static const PFNEGLQUERYDEVICEATTRIBEXTPROC eglQueryDeviceAttribEXT =
      (PFNEGLQUERYDEVICEATTRIBEXTPROC)eglGetProcAddress("eglQueryDeviceAttribEXT");
#endif

  EGLint numDevices = 0;
  if (eglQueryDevicesEXT != nullptr) {
    MAPD_CHECK_EGL_ERROR(eglQueryDevicesEXT(0, nullptr, &numDevices));
    if (numDevices > 0) {
      eglDevices.resize(numDevices);
      MAPD_CHECK_EGL_ERROR(
          eglQueryDevicesEXT(numDevices, eglDevices.data(), &numDevices));
    }
  }

#ifndef HAVE_CUDA
  if (eglQueryDevicesEXT == nullptr) {
    LOG(INFO) << "EGL_EXT_device_enumeration extension is not supported. Using default "
                 "display for EGL context.";
    return;
  }
  if (numDevices == 0) {
    // On non-cuda builds, we can still support devices that don't support
    // eqlQueryDevicesEXT
    supportsDeviceEnumeration = false;
    return;
  }
#else   // !HAVE_CUDA
  RUNTIME_EX_ASSERT(eglQueryDevicesEXT != nullptr,
                    "EGL_EXT_device_enumeration extension is not supported.");
  RUNTIME_EX_ASSERT(eglQueryDeviceAttribEXT != nullptr,
                    "EGL_EXT_device_query extension is not supported.");
  RUNTIME_EX_ASSERT(numDevices > 0, "EGL device enumeration found 0 queryable devices.");
  supportsDeviceEnumeration = true;

  std::set<EGLAttrib> visitedCudaDevices;

  eglDevices.erase(std::remove_if(eglDevices.begin(),
                                  eglDevices.end(),
                                  [&](EGLDeviceEXT eglDevice) {
                                    EGLAttrib cudaDevice;
                                    eglQueryDeviceAttribEXT(
                                        eglDevice, EGL_CUDA_DEVICE_NV, &cudaDevice);

                                    CUdevice dev;
                                    auto result = cuDeviceGet(&dev, cudaDevice);

                                    // NOTE: on 04/28/2017 it was noticed that on a
                                    // mult-gpu machine with 375.39 drivers and using the
                                    // CUDA_VISIBLE_DEVICES env var = 0, the above
                                    // eglQueryDeviceAttribEXT call was returning the same
                                    // cuda device for several gpus. visitedCudaDevices
                                    // was added to avert this, but perhaps there's a
                                    // better way to check for this.
                                    return result != CUDA_SUCCESS ||
                                           !visitedCudaDevices.insert(cudaDevice).second;
                                  }),
                   eglDevices.end());

  std::sort(eglDevices.begin(), eglDevices.end(), [&](EGLDeviceEXT a, EGLDeviceEXT b) {
    EGLAttrib aval, bval;

    eglQueryDeviceAttribEXT(a, EGL_CUDA_DEVICE_NV, &aval);
    eglQueryDeviceAttribEXT(b, EGL_CUDA_DEVICE_NV, &bval);

    return aval < bval;
  });
#endif  // HAVE_CUDA
}

uint32_t EglDeviceInfo::numDevices() const {
  return supportsDeviceEnumeration ? eglDevices.size() : 1;
}

/*
EglPlatform
*/
EglPlatform::EglPlatform()
    : _deviceCreateCount(0), _initContext(EGL_NO_CONTEXT), _initDisplay(EGL_NO_DISPLAY) {
  _deviceInfoPtr = std::make_shared<EglDeviceInfo>();
  _displayMgrPtr = std::make_unique<EglDisplayManager>(_deviceInfoPtr);
}

EglPlatform::~EglPlatform() {
  _displayMgrPtr = nullptr;
  _deviceInfoPtr = nullptr;
}

// Attribute setup for creating simple headless glcontext for version querying
static const EGLint configAttribs[] = {EGL_SURFACE_TYPE,
                                       EGL_PBUFFER_BIT,
                                       EGL_BLUE_SIZE,
                                       8,
                                       EGL_GREEN_SIZE,
                                       8,
                                       EGL_RED_SIZE,
                                       8,
                                       EGL_DEPTH_SIZE,
                                       8,
                                       EGL_RENDERABLE_TYPE,
                                       EGL_OPENGL_BIT,
                                       EGL_NONE};

static const int pbufferWidth = 1;
static const int pbufferHeight = 1;

static const EGLint pbufferAttribs[] = {
    EGL_WIDTH,
    pbufferWidth,
    EGL_HEIGHT,
    pbufferHeight,
    EGL_NONE,
};

void EglPlatform::_createInitContext(uint32_t startGpu) {
  // Grab the EGLDisplay for the first device in the list in order to query API versions
  // and extensions. In cases where we support Cuda and enumeration, then this will be
  // the first cuda device in the list and give us the nvidia API versions. In cases where
  // device enumeration is not available (and no cuda), this will return the
  // default display, which is the only other possible option here.
  // We don't bother adding this to the active Display map as it is a temporary context
  // only for API version queries.
  _initDisplay = _displayMgrPtr->_getEGLDisplayFromDevice(startGpu);
  EGLint major, minor;
  MAPD_CHECK_EGL_ERROR(eglInitialize(_initDisplay, &major, &minor));

  // Check Egl version >= 1.4
  RUNTIME_EX_ASSERT(
      major == 1,
      "EGL version 1.x required. Current major version: " + std::to_string(major));
  RUNTIME_EX_ASSERT(
      minor > 3,
      "EGL version earlier than 1.4 are not supported. Current EGL version: " +
          std::to_string(major) + "." + std::to_string(minor));

  _eglApiVersion.first = major;
  _eglApiVersion.second = minor;

  EGLint numConfigs;
  EGLConfig eglCfg;
  MAPD_CHECK_EGL_ERROR(
      eglChooseConfig(_initDisplay, configAttribs, &eglCfg, 1, &numConfigs));
  EGLSurface eglSurf =
      MAPD_CHECK_EGL_ERROR(eglCreatePbufferSurface(_initDisplay, eglCfg, pbufferAttribs));
  eglBindAPI(EGL_OPENGL_API);

  _initContext =
      MAPD_CHECK_EGL_ERROR(eglCreateContext(_initDisplay, eglCfg, EGL_NO_CONTEXT, NULL));
  MAPD_CHECK_EGL_ERROR(eglMakeCurrent(_initDisplay, eglSurf, eglSurf, _initContext));

  glbinding::Binding::initialize(eglGetProcAddress, false);
  glbinding::Binding::useCurrentContext();

  const char* glVersion =
      (const char*)MAPD_CHECK_GL_ERROR(gl::glGetString(gl::GL_VERSION));
  if (glVersion) {
    sscanf(glVersion, "%d.%d", &_openglApiVersion.first, &_openglApiVersion.second);
  }

  LOG(INFO) << "EGL Version: " << _eglApiVersion.first << "." << _eglApiVersion.second
            << ".";
  LOG(INFO) << "OpenGL Version: " << _openglApiVersion.first << "."
            << _openglApiVersion.second << ".";
}

void EglPlatform::_destroyInitContext() {
  if (_initContext != EGL_NO_CONTEXT) {
    MAPD_CHECK_EGL_ERROR(
        eglMakeCurrent(_initDisplay, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT));
    glbinding::Binding::releaseCurrentContext();
    MAPD_CHECK_EGL_ERROR(eglDestroyContext(_initDisplay, _initContext));
    _initContext = EGL_NO_CONTEXT;
  }
  if (_initDisplay != EGL_NO_DISPLAY) {
    eglTerminate(_initDisplay);
    _initDisplay = EGL_NO_DISPLAY;
  }
}

uint32_t EglPlatform::_getNumGpus() const {
  return _deviceInfoPtr->numDevices();
}

MajorMinorPair EglPlatform::_getOpenGLVersion() const {
  return _openglApiVersion;
}

DeviceContextShPtr EglPlatform::_createDeviceContext(
    const BaseDriver& driver,
    const Settings::WindowSettings& windowSettings,
    const Settings::RendererSettings& rendererSettings) {
  // Get the deviceId from settings for now
  // TODO(scb): device UUID
  DeviceId gpuId = rendererSettings.getIntSetting(Settings::IntSetting::GPU_ID);
  // create a "window" for the device
  auto windowPtr =
      std::make_shared<EglWindow>(windowSettings, _displayMgrPtr.get(), gpuId);
  RUNTIME_EX_ASSERT(windowPtr != nullptr, "Failed to create EglWindow");

  // create the devicecontext
  auto contextPtr = std::make_shared<EglContext>(driver, rendererSettings, gpuId);
  RUNTIME_EX_ASSERT(contextPtr != nullptr, "Failed to create EglGLDeviceContext");
  contextPtr->_createContext(windowPtr, _eglApiVersion, _openglApiVersion);

  return contextPtr;
}

}  // namespace GL
}  // namespace GfxDriver
