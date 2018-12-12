#include "DeviceContext.h"

namespace GfxDriver {

using Settings::RendererSettings;

thread_local DeviceContext* g_currentDeviceCtx;
std::mutex DeviceContext::_currDeviceCtxMutex;

DeviceContext::ContextGuard::ContextGuard(const DeviceContext* deviceCtx, bool doRestore)
    : _doRestoreOnDelete(doRestore) {
  std::lock_guard<std::mutex> lock(_currDeviceCtxMutex);
  _prevDeviceCtx = g_currentDeviceCtx;
  if (deviceCtx) {
    // scb - using const cast here while working on moving as much upstream code as
    // possible to storing const device pointers and references
    const_cast<DeviceContext*>(deviceCtx)->_makeActiveOnCurrentThread();
  }
}

DeviceContext::ContextGuard::~ContextGuard() {
  if (_doRestoreOnDelete) {
    std::lock_guard<std::mutex> lock(_currDeviceCtxMutex);
    if (_prevDeviceCtx == nullptr) {
      // It's possible for makeInactive to be called within the lifetime of
      // the guard object, so we need to sanity check the global pointer.
      if (g_currentDeviceCtx != nullptr) {
        g_currentDeviceCtx->_makeInactiveImpl();
        g_currentDeviceCtx = nullptr;
      }
    } else if (g_currentDeviceCtx != _prevDeviceCtx) {
      // scb - using const cast here while working on moving as much upstream code as
      // possible to storing const device pointers and references
      const_cast<DeviceContext*>(_prevDeviceCtx)->_makeActiveOnCurrentThread();
    }
  }
}

void DeviceContext::ContextGuard::activate(const DeviceContext* deviceCtx) {
  std::lock_guard<std::mutex> lock(_currDeviceCtxMutex);
  const_cast<DeviceContext*>(deviceCtx)->_makeActiveOnCurrentThread();
}

DeviceContext::DeviceContext(const RendererSettings& settings) : _settings(settings) {}

DeviceContext::~DeviceContext() {
  _shaderBuilderPtr = nullptr;
}

DeviceContext* DeviceContext::getCurrentThreadDevice() {
  std::lock_guard<std::mutex> thread_lock(_currDeviceCtxMutex);
  return g_currentDeviceCtx;
}

void DeviceContext::_makeActiveOnCurrentThread() {
  // lock access to the current renderer / current window

  // TODO(scb) Since this function checks the active context globals
  // it must not be called outside the mutex lock. Egl calls it during
  // startup and shutdown without locking, which is technically safe, but
  // not a good idea. This whole thing needs to be made safer.
  // std::lock_guard<std::mutex> thread_lock(_currDeviceCtxMutex);
  if (g_currentDeviceCtx == this) {
    // already active
    return;
  }

  _makeActiveOnCurrentThreadImpl();

  g_currentDeviceCtx = this;
}

void DeviceContext::makeInactive() {
  std::lock_guard<std::mutex> thread_lock(_currDeviceCtxMutex);
  if (g_currentDeviceCtx == this) {
    _makeInactiveImpl();

    g_currentDeviceCtx = nullptr;
  }
}

bool DeviceContext::isActiveOnCurrentThread() const {
  std::lock_guard<std::mutex> thread_lock(_currDeviceCtxMutex);
  if (g_currentDeviceCtx != this) {
    return false;
  }
  return true;
}

ShaderCompiler::Builder* DeviceContext::getShaderBuilder() const {
  return _shaderBuilderPtr.get();
}

void DeviceContext::_setShaderBuilder(ShaderCompiler::BuilderShPtr shaderBuilder) {
  _shaderBuilderPtr = shaderBuilder;
}

}  // namespace GfxDriver
