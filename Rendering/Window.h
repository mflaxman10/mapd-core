#ifndef RENDERING_WINDOW_H_
#define RENDERING_WINDOW_H_

#include <string>
#include <vector>
#include "Objects/Viewport.h"
#include "Settings/WindowSettings.h"
#include "Types.h"

namespace Rendering {

class Window {
 public:
  virtual ~Window();

  /** Returns true if the window has been properly initialized **/
  bool isInitialized() { return _initialized; }

  /**
   * Gets the settings of the window
   */
  Settings::WindowSettings getWindowSettings() const;

  /**
   * Gets the settings of the window as a constant reference.
   */
  const Settings::WindowSettings& getWindowSettingsRef() const;

  /**
   * Gets specific window settings
   */
  int32_t getIntSetting(const std::string& setting) const;
  int32_t getIntSetting(Settings::IntSetting setting) const;

  Settings::IntConstant getIntSettingAsConstant(const std::string& setting) const;
  Settings::IntConstant getIntSettingAsConstant(Settings::IntSetting setting) const;

  std::string getStrSetting(const std::string& setting) const;
  std::string getStrSetting(Settings::StrSetting setting) const;

  virtual void swapBuffers() = 0;

  /**
   * Viewport related funcs
   */

  /**
   * Sets the viewport for the window.
   * NOTE: The non-virtual function calls the virtual one
   * under the hood. Any subclass, if it needs to override
   * the virtual function, must call this function as well
   * to ensure full completion of setting the viewport.
   */
  void setViewport(const Objects::Viewport& viewport);
  void setViewport(int32_t x, int32_t y, int32_t w, int32_t h);

  /**
   * Gets a copy of the current viewport
   */
  Objects::Viewport getViewport() const;

  int32_t getWidth() const;
  int32_t getHeight() const;

  // TODO(croot): add an window type enum and get the window type?
  bool isGLWindow() { return _type == RendererType::OPENGL; }

  std::string getName() const;

 protected:
  explicit Window(RendererType type, const Settings::WindowSettings& windowSettings);

  bool _initialized;
  RendererType _type;
  Settings::WindowSettings _settings;

  RendererWkPtr _rendererPtr;

  void attachRenderer(RendererShPtr renderer);
  void detachRenderer();

 private:
  /* Called immediately after construction to initialize all resources **/
  void _initialize(RendererShPtr renderer);

  /**
   * Should be overridden in derived classed to initialize resources.
   * This will be called inside the initialize() method.
   */
  virtual void _init(RendererShPtr renderer) = 0;

  friend class Renderer;
  friend class RendererFactory;
  friend class RendererFactoryImpl;
};

}  // namespace Rendering

#endif  // RENDERING_WINDOW_H_
