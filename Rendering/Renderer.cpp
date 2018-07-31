#include "Renderer.h"
#include "Window.h"

namespace Rendering {

using Settings::RendererSettings;

RendererId Renderer::_rendererCreateCount = 0;

thread_local Renderer* g_currentRenderer;
thread_local Window* g_currentWindow;

std::mutex Renderer::_currRendererMtx;

// TODO(scb): make sure g_currentWindow is handled properly
Renderer::ContextGuard::ContextGuard(Renderer* renderer, bool doRestore)
    : _doRestoreOnDelete(doRestore) {
  std::lock_guard<std::mutex> lock(_currRendererMtx);
  _prevRenderer = g_currentRenderer;
  if (renderer) {
    renderer->_makeActiveOnCurrentThread();
  }
}

Renderer::ContextGuard::~ContextGuard() {
  if (_doRestoreOnDelete) {
    std::lock_guard<std::mutex> lock(_currRendererMtx);
    if (_prevRenderer == nullptr) {
      // It's possible for makeInactive to be called within the lifetime of
      // the guard object, so we need to sanity check the global pointer.
      if (g_currentRenderer != nullptr) {
        g_currentRenderer->_makeInactiveImpl();

        g_currentRenderer = nullptr;
        g_currentWindow = nullptr;
      }
    } else if (g_currentRenderer != _prevRenderer) {
      _prevRenderer->_makeActiveOnCurrentThread();
    }
  }
}

void Renderer::ContextGuard::activate(Renderer* renderer) {
  std::lock_guard<std::mutex> lock(_currRendererMtx);
  renderer->_makeActiveOnCurrentThread();
}

Renderer::Renderer(const RendererSettings& settings)
    : _windowPtr(nullptr), _initialized(false), _settings(settings) {
  _id = _rendererCreateCount++;
}

Renderer::~Renderer() {
  _windowPtr->detachRenderer();
}

Renderer* Renderer::getCurrentThreadRenderer() {
  std::lock_guard<std::mutex> thread_lock(_currRendererMtx);
  return g_currentRenderer;
}

void Renderer::_makeActiveOnCurrentThread() {
  // lock access to the current renderer / current window
  //  std::lock_guard<std::mutex> thread_lock(_currRendererMtx);
  Window* win = _windowPtr.get();

  if (g_currentRenderer == this && g_currentWindow == win) {
    // already active
    return;
  }

  _makeActiveOnCurrentThreadImpl();

  g_currentRenderer = this;
  g_currentWindow = win;

  return;
}

void Renderer::makeInactive() {
  std::lock_guard<std::mutex> thread_lock(_currRendererMtx);
  if (g_currentRenderer == this) {
    _makeInactiveImpl();

    g_currentRenderer = nullptr;
    g_currentWindow = nullptr;
  }
}

bool Renderer::isActiveOnCurrentThread() {
  std::lock_guard<std::mutex> thread_lock(_currRendererMtx);
  if (g_currentRenderer != this || g_currentWindow != _windowPtr.get()) {
    return false;
  }
  return true;
}

/**
 * Called to attach a window to the renderer. This
 * should only be called by a Window instance.
 */
void Renderer::attachWindow(WindowShPtr window) {
  RUNTIME_EX_ASSERT(_windowPtr == nullptr,
                    "Cannot attach window to renderer. It already has an attached window "
                    "and only 1 is allowed currently.");

  RUNTIME_EX_ASSERT(_verifyWindowIsAttachable(window),
                    "Cannot attach window to renderer. Window failed verification.");

  _windowPtr = window;
}

/**
 * Called to detach the window from the renderer. This function
 * should only be called by the attached Window instance.
 */
void Renderer::detachWindow() {
  _windowPtr = nullptr;
}

}  // namespace Rendering
