#include "Renderer.h"
#include "Window.h"

namespace Rendering {

using Settings::RendererSettings;

RendererId Renderer::rendererCnt = 0;

Renderer::Renderer(const RendererSettings& settings)
    : _windowPtr(nullptr), _initialized(false), _settings(settings) {
  _id = rendererCnt++;
}

Renderer::~Renderer() {
  _windowPtr->detachRenderer();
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
