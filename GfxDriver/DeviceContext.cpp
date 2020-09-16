#include "GfxDriver/DeviceContext.h"

#include "GfxDriver/DriverInstance.h"

namespace gfx {

thread_local DeviceContext* g_current_device_context = nullptr;
std::mutex DeviceContext::device_context_mutex_;

DeviceContext::ContextGuard::ContextGuard(const DeviceContext* device_context,
                                          bool do_restore)
    : do_restore_on_delete_(do_restore) {
  std::lock_guard<std::mutex> lock(device_context_mutex_);
  prev_device_context_ = g_current_device_context;
  if (device_context) {
    // scb - using const cast here while working on moving as much upstream code as
    // possible to storing const device pointers and references
    const_cast<DeviceContext*>(device_context)->makeActiveOnCurrentThread();
  }
}

DeviceContext::ContextGuard::~ContextGuard() {
  if (do_restore_on_delete_) {
    std::lock_guard<std::mutex> lock(device_context_mutex_);
    if (prev_device_context_ == nullptr) {
      // It's possible for makeInactive to be called within the lifetime of
      // the guard object, so we need to sanity check the global pointer.
      if (g_current_device_context != nullptr) {
        g_current_device_context->makeInactiveImpl();
        g_current_device_context = nullptr;
      }
    } else if (g_current_device_context != prev_device_context_) {
      // scb - using const cast here while working on moving as much upstream code as
      // possible to storing const device pointers and references
      const_cast<DeviceContext*>(prev_device_context_)->makeActiveOnCurrentThread();
    }
  }
}

void DeviceContext::ContextGuard::activate(const DeviceContext* deviceCtx) {
  std::lock_guard<std::mutex> lock(device_context_mutex_);
  const_cast<DeviceContext*>(deviceCtx)->makeActiveOnCurrentThread();
}

DeviceContext::DeviceContext(const BaseDriver& driver) : driver_(driver) {}

CommandList& DeviceContext::getCommandList() const {
  CHECK(command_list_);
  return *command_list_;
}

CommandExecutor& DeviceContext::getCommandExecutor() const {
  CHECK(command_executor_);
  return *command_executor_;
}

DeviceContext* DeviceContext::getCurrentThreadDevice() {
  std::lock_guard<std::mutex> thread_lock(device_context_mutex_);
  return g_current_device_context;
}

void DeviceContext::destructBase() {
  command_list_ = nullptr;
  command_executor_ = nullptr;
  makeInactive();
}

void DeviceContext::makeActiveOnCurrentThread() {
  // lock access to the current renderer / current window

  // TODO(scb) Since this function checks the active context globals
  // it must not be called outside the mutex lock. Egl calls it during
  // startup and shutdown without locking, which is technically safe, but
  // not a good idea. This whole thing needs to be made safer.
  // std::lock_guard<std::mutex> thread_lock(device_context_mutex_);
  if (g_current_device_context == this) {
    // already active
    return;
  }

  makeActiveOnCurrentThreadImpl();

  g_current_device_context = this;
}

void DeviceContext::makeInactive() {
  std::lock_guard<std::mutex> thread_lock(device_context_mutex_);
  if (g_current_device_context == this) {
    makeInactiveImpl();

    g_current_device_context = nullptr;
  }
}

bool DeviceContext::isActiveOnCurrentThread() const {
  std::lock_guard<std::mutex> thread_lock(device_context_mutex_);
  if (g_current_device_context != this) {
    return false;
  }
  return true;
}

const bool DeviceContext::queryDriverCapability(const DriverCapability flag) const {
  return driver_.queryCapability(flag);
}

DriverType DeviceContext::getDriverType() const {
  return driver_.getDriverType();
}

}  // namespace gfx
