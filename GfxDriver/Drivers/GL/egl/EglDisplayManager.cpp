#define EGL_EGLEXT_PROTOTYPES  // for EGL extensions
#include <EGL/egl.h>
#include <EGL/eglext.h>

#include "../../../RenderError.h"

#include "EglDisplayManager.h"
#include "EglError.h"
#include "EglPlatform.h"

#ifdef HAVE_CUDA
#include <cuda.h>
#else
#include <Shared/nocuda.h>
#endif  // HAVE_CUDA

namespace GfxDriver {
namespace GL {

EglDisplay::EglDisplay(EGLDisplay& eglDpy) : _dpy(eglDpy) {}

EglDisplay::~EglDisplay() {
  EGLBoolean hasErrors = MAPD_CHECK_EGL_ERROR(eglTerminate(_dpy));
  RUNTIME_EX_ASSERT(hasErrors == EGL_TRUE, "EGL error trying to terminate EGL display.");
}

EGLDisplay EglDisplay::getEGLDisplay() const {
  return _dpy;
}

EglDisplayManager::EglDisplayManager(EglDeviceInfoShPtr deviceInfoPtr)
    : _deviceInfoPtr(deviceInfoPtr) {}

EglDisplayManager::~EglDisplayManager() {
  _deviceInfoPtr = nullptr;
}

EGLDisplay EglDisplayManager::_getEGLDisplayFromDevice(uint32_t deviceNum) {
  static const PFNEGLGETPLATFORMDISPLAYEXTPROC eglGetPlatformDisplayEXT =
      (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");

#ifndef HAVE_CUDA
  // When not using Cuda device enumeration isn't required
  // If cuda is enabled we will never hit this as device enumeration will have already
  // thrown an exception. This check is in place for maintenance safety
  if (!_deviceInfoPtr->supportsDeviceEnumeration) {
    return MAPD_CHECK_EGL_ERROR(eglGetDisplay(EGL_DEFAULT_DISPLAY));
  }
#endif  // !HAVE_CUDA

  RUNTIME_EX_ASSERT(deviceNum < _deviceInfoPtr->numDevices(),
                    "Cannot get gpu device " + std::to_string(deviceNum) +
                        ". There are only " +
                        std::to_string(_deviceInfoPtr->numDevices()) + " available.");
  return MAPD_CHECK_EGL_ERROR(eglGetPlatformDisplayEXT(
      EGL_PLATFORM_DEVICE_EXT, _deviceInfoPtr->eglDevices[deviceNum], 0));
}

EglDisplayShPtr EglDisplayManager::_openEGLDisplay(uint32_t deviceNum,
                                                   int& eglMajorVersion,
                                                   int& eglMinorVersion) {
  EGLDisplay dpy = _getEGLDisplayFromDevice(deviceNum);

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

  return std::make_shared<EglDisplay>(dpy);
}

EglDisplayShPtr EglDisplayManager::connectToDisplay(uint32_t deviceNum) {
  EglDisplayShPtr rtnDisplayPtr;

  OpenDisplayMap::iterator itr;
  if ((itr = _openedDisplayMap.find(deviceNum)) == _openedDisplayMap.end()) {
    int eglMajorVersion, eglMinorVersion;
    rtnDisplayPtr = _openEGLDisplay(deviceNum, eglMajorVersion, eglMinorVersion);

    _openedDisplayMap.insert(
        {deviceNum,
         std::make_pair(EglDisplayWkPtr(rtnDisplayPtr),
                        std::make_pair(eglMajorVersion, eglMinorVersion))});
  } else {
    rtnDisplayPtr = itr->second.first.lock();
    if (!rtnDisplayPtr) {
      int eglMajorVersion, eglMinorVersion;
      rtnDisplayPtr = _openEGLDisplay(deviceNum, eglMajorVersion, eglMinorVersion);
      itr->second.first = rtnDisplayPtr;
      itr->second.second.first = eglMajorVersion;
      itr->second.second.second = eglMinorVersion;
    }
  }

  return rtnDisplayPtr;
}

}  // namespace GL
}  // namespace GfxDriver
