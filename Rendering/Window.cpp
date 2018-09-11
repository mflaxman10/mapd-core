#include "Window.h"
#include "Renderer.h"

namespace Rendering {

using Objects::Viewport;
using Settings::IntConstant;
using Settings::IntSetting;
using Settings::StrSetting;
using Settings::WindowSettings;

Window::Window(RendererType type, const WindowSettings& windowSettings)
    : _initialized(false), _type(type), _settings(windowSettings) {}

Window::~Window() {
  if (auto ptr = _rendererPtr.lock()) {
    ptr->detachWindow();
  }
}

void Window::attachRenderer(RendererShPtr renderer) {
  RUNTIME_EX_ASSERT(
      !_rendererPtr.lock(),
      "Cannot attach renderer to window. It already has an attached renderer.");

  if (!isInitialized()) {
    _initialize(renderer);
  }

  if (!renderer->isInitialized()) {
    renderer->initialize();
  }

  _rendererPtr = renderer;
}

void Window::detachRenderer() {
  _rendererPtr.reset();
}

void Window::_initialize(RendererShPtr rendererPtr) {
  RUNTIME_EX_ASSERT(rendererPtr != nullptr,
                    "Cannot initialize a window with an undefined renderer.");
  _init(rendererPtr);
  _initialized = true;
}

WindowSettings Window::getWindowSettings() const {
  return _settings;
}

const WindowSettings& Window::getWindowSettingsRef() const {
  return _settings;
}

int32_t Window::getIntSetting(const std::string& setting) const {
  return _settings.getIntSetting(setting);
}

int32_t Window::getIntSetting(IntSetting setting) const {
  return _settings.getIntSetting(setting);
}

IntConstant Window::getIntSettingAsConstant(const std::string& setting) const {
  return _settings.getIntSettingAsConstant(setting);
}

IntConstant Window::getIntSettingAsConstant(IntSetting setting) const {
  return _settings.getIntSettingAsConstant(setting);
}

std::string Window::getStrSetting(const std::string& setting) const {
  return _settings.getStrSetting(setting);
}

std::string Window::getStrSetting(StrSetting setting) const {
  return _settings.getStrSetting(setting);
}

void Window::setViewport(const Viewport& viewport) {
  setViewport(
      viewport.getXPos(), viewport.getYPos(), viewport.getWidth(), viewport.getHeight());
}

void Window::setViewport(int32_t x, int32_t y, int32_t w, int32_t h) {
  _settings.setViewport(x, y, w, h);
}

Viewport Window::getViewport() const {
  return _settings.getViewport();
}

int32_t Window::getWidth() const {
  return _settings.getViewport().getWidth();
}

int32_t Window::getHeight() const {
  return _settings.getViewport().getHeight();
}

std::string Window::getName() const {
  return _settings.getName();
}

}  // namespace Rendering
