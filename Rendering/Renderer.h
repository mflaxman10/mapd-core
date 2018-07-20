#ifndef RENDERING_RENDERER_H_
#define RENDERING_RENDERER_H_

#include <vector>
#include "Colors/Types.h"
#include "Settings/RendererSettings.h"
#include "Types.h"

namespace Rendering {

using Settings::RendererSettings;

class Renderer {
 public:
  virtual ~Renderer();

  virtual void initialize() = 0;

  virtual void makeActiveOnCurrentThread() = 0;

  virtual void makeInactive() = 0;
  virtual bool isActiveOnCurrentThread() = 0;

  virtual void setClearColor(const Colors::ColorRGBA& color) = 0;
  virtual void setClearColor(const std::array<float, 4>& color) = 0;
  virtual void setClearColor(const float r,
                             const float g,
                             const float b,
                             const float a) = 0;
  virtual void setClearDepth(const float depth) = 0;

  virtual void clearColor() = 0;
  virtual void clearDepth() = 0;
  virtual void clearAll() = 0;

  virtual bool isGLRenderer() { return false; }

  /** Returns true if the renderer has been properly initialized **/
  bool isInitialized() { return _initialized; }

  RendererId getId() const { return _id; }

 protected:
  Renderer(const RendererSettings& settings);

  /** A back references to the window that this renderer can draw to **/
  WindowShPtr _windowPtr;

  /** Set to true when the renderer has been fully initialized **/
  bool _initialized;

  RendererSettings _settings;

  /** Called by derived classes to set as initialized **/
  void setInitialized() { _initialized = true; }

  /**
   * Called to attach a window to the renderer. This function
   * should only be called by a Window instance.
   */
  void attachWindow(WindowShPtr window);

  /**
   * Called to detach a window from the renderer. This function
   * should only be called by the attached Window instance.
   */
  void detachWindow();

 private:
  static RendererId rendererCnt;

  /** Verifies that a window is attachable. This is called
   * during the attachWindow() method and should be overridden
   * by derived classes.
   */
  virtual bool _verifyWindowIsAttachable(const WindowShPtr window) = 0;

  RendererId _id;

  friend class Window;
  friend class RendererFactory;
};

}  // namespace Rendering

#endif  // RENDERING_RENDERER_H_
