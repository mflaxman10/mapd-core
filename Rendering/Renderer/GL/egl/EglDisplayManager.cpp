#define EGL_EGLEXT_PROTOTYPES  // for EGL extensions
#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <algorithm>
#include <set>
#include <vector>
#include "../../../RenderError.h"
#include "EglDisplayManager.h"
#include "MapDEGL.h"

#ifdef HAVE_CUDA
#include <cuda.h>
#else
#include <Shared/nocuda.h>
#endif  // HAVE_CUDA

namespace Rendering {
namespace GL {
namespace EGL {

struct EglDeviceInfo {
  EglDeviceInfo(size_t maxDevices)
      : eglDevices(maxDevices), supportsDeviceEnumeration(true) {
    static const PFNEGLQUERYDEVICESEXTPROC eglQueryDevicesEXT =
        (PFNEGLQUERYDEVICESEXTPROC)eglGetProcAddress("eglQueryDevicesEXT");
#ifdef HAVE_CUDA
    RUNTIME_EX_ASSERT(eglQueryDevicesEXT,
                      "EGL_EXT_device_enumeration extension is not supported.");
#endif  // HAVE_CUDA
    size_t numDevices = 0;

#ifdef HAVE_CUDA
    MAPD_CHECK_EGL_ERROR(eglQueryDevicesEXT(
        maxDevices, &eglDevices[0], reinterpret_cast<int*>(&numDevices)));
#else   // !HAVE_CUDA
    if (eglQueryDevicesEXT) {
      MAPD_CHECK_EGL_ERROR(eglQueryDevicesEXT(
          maxDevices, &eglDevices[0], reinterpret_cast<int*>(&numDevices)));
    } else {
      LOG(INFO) << "EGL_EXT_device_enumeration extension is not supported. Using default "
                   "display for EGL context.";
    }
#endif  // HAVE_CUDA
    eglDevices.resize(numDevices);
#ifndef HAVE_CUDA
    if (numDevices == 0) {
      // On non-cuda builds, we can still support devices that don't support
      // eqlQueryDevicesEXT
      supportsDeviceEnumeration = false;
      return;
    }
#endif  // !HAVE_CUDA

    static const PFNEGLQUERYDEVICEATTRIBEXTPROC eglQueryDeviceAttribEXT =
        (PFNEGLQUERYDEVICEATTRIBEXTPROC)eglGetProcAddress("eglQueryDeviceAttribEXT");
    RUNTIME_EX_ASSERT(eglQueryDeviceAttribEXT,
                      "EGL_EXT_device_query extension is not supported.");

    std::set<EGLAttrib> visitedCudaDevices;

#ifdef HAVE_CUDA
    eglDevices.erase(
        std::remove_if(eglDevices.begin(),
                       eglDevices.end(),
                       [&](EGLDeviceEXT eglDevice) {
                         EGLAttrib cudaDevice;
                         eglQueryDeviceAttribEXT(
                             eglDevice, EGL_CUDA_DEVICE_NV, &cudaDevice);

                         CUdevice dev;
                         auto result = cuDeviceGet(&dev, cudaDevice);

                         // NOTE: on 04/28/2017 it was noticed that on a mult-gpu machine
                         // with 375.39 drivers and using the CUDA_VISIBLE_DEVICES env
                         // var = 0, the above eglQueryDeviceAttribEXT call was returning
                         // the same cuda device for several gpus.
                         // visitedCudaDevices was added to avert this, but perhaps
                         // there's a better way to check for this.
                         return result != CUDA_SUCCESS ||
                                !visitedCudaDevices.insert(cudaDevice).second;
                       }),
        eglDevices.end());
#endif

    std::sort(eglDevices.begin(), eglDevices.end(), [&](EGLDeviceEXT a, EGLDeviceEXT b) {
      EGLAttrib aval, bval;

      eglQueryDeviceAttribEXT(a, EGL_CUDA_DEVICE_NV, &aval);
      eglQueryDeviceAttribEXT(b, EGL_CUDA_DEVICE_NV, &bval);

      return aval < bval;
    });
  }

  size_t numDevices() const { return supportsDeviceEnumeration ? eglDevices.size() : 1; }

  std::vector<EGLDeviceEXT> eglDevices;
  bool supportsDeviceEnumeration;
};

static const EglDeviceInfo& getEglDeviceInfo() {
  static const EglDeviceInfo deviceInfo(
      32);  // NOTE: may need to increase this for systems with many gpus

  return deviceInfo;
}

static size_t getNumDevices() {
  return getEglDeviceInfo().numDevices();
}

static EGLDisplay getEGLDisplayFromDevice(size_t device) {
  static const PFNEGLGETPLATFORMDISPLAYEXTPROC eglGetPlatformDisplayEXT =
      (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");

  const EglDeviceInfo info = getEglDeviceInfo();
#ifndef HAVE_CUDA
  if (!info.supportsDeviceEnumeration) {
    return MAPD_CHECK_EGL_ERROR(eglGetDisplay(EGL_DEFAULT_DISPLAY));
  }
#endif  // !HAVE_CUDA

  RUNTIME_EX_ASSERT(device < info.numDevices(),
                    "Cannot get gpu device " + std::to_string(device) +
                        ". There are only " + std::to_string(info.numDevices()) +
                        " available.");
  return MAPD_CHECK_EGL_ERROR(
      eglGetPlatformDisplayEXT(EGL_PLATFORM_DEVICE_EXT, info.eglDevices[device], 0));
}

EglDisplay::EglDisplay(EGLDisplay& eglDpy) : _dpy(eglDpy) {}

EglDisplay::~EglDisplay() {
  EGLBoolean hasErrors = MAPD_CHECK_EGL_ERROR(eglTerminate(_dpy));
  RUNTIME_EX_ASSERT(hasErrors == EGL_TRUE, "EGL error trying to terminate EGL display.");
}

EGLDisplay EglDisplay::getEGLDisplay() {
  return _dpy;
}

static EglDisplayShPtr openEGLDisplay(size_t deviceNum,
                                      int& eglMajorVersion,
                                      int& eglMinorVersion) {
  EGLDisplay dpy = getEGLDisplayFromDevice(deviceNum);

  RUNTIME_EX_ASSERT(
      dpy != EGL_NO_DISPLAY,
      "Cannot open EGL display for device " + std::to_string(deviceNum) + ".");

  // now initialize the display
  EGLBoolean hasErrors =
      MAPD_CHECK_EGL_ERROR(eglInitialize(dpy, &eglMajorVersion, &eglMinorVersion));
  LOG(INFO) << "Initialization call returned successfully.";
  RUNTIME_EX_ASSERT(
      hasErrors == EGL_TRUE,
      "EGL error trying to initialize display for device " + std::to_string(deviceNum));

  return EglDisplayShPtr(new EglDisplay(dpy));
}

EglDisplayManager::EglDisplayManager() {}

EglDisplayManager::~EglDisplayManager() {}

size_t EglDisplayManager::getNumGpus() const {
  return getNumDevices();
}

EglDisplayShPtr EglDisplayManager::connectToDisplay(size_t deviceNum) {
  EglDisplayShPtr rtnDisplayPtr;

  OpenDisplayMap::iterator itr;
  if ((itr = _openedDisplayMap.find(deviceNum)) == _openedDisplayMap.end()) {
    int eglMajorVersion, eglMinorVersion;
    rtnDisplayPtr = openEGLDisplay(deviceNum, eglMajorVersion, eglMinorVersion);

    _openedDisplayMap.insert(
        {deviceNum,
         std::make_pair(EglDisplayWkPtr(rtnDisplayPtr),
                        std::make_pair(eglMajorVersion, eglMinorVersion))});
  } else {
    rtnDisplayPtr = itr->second.first.lock();
    if (!rtnDisplayPtr) {
      int eglMajorVersion, eglMinorVersion;
      rtnDisplayPtr = openEGLDisplay(deviceNum, eglMajorVersion, eglMinorVersion);
      itr->second.first = rtnDisplayPtr;
      itr->second.second.first = eglMajorVersion;
      itr->second.second.second = eglMinorVersion;
    }
  }

  return rtnDisplayPtr;
}

}  // namespace EGL
}  // namespace GL
}  // namespace Rendering
