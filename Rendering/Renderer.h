#ifndef RENDERING_RENDERER_H_
#define RENDERING_RENDERER_H_

#include "Types.h"

#include "Colors/Types.h"
#include "Settings/RendererSettings.h"

#include <mutex>
#include <vector>

namespace Rendering {

using Settings::RendererSettings;

enum class DeviceCapability : uint8_t { Int64VertexAttribs };

class Renderer {
 public:
  class ContextGuard {
   public:
    explicit ContextGuard(Renderer* renderer, bool doRestoreOnDelete = false);
    ~ContextGuard();

    // activate a different context but don't change any other state. Allows
    // sequential activation of multiple contexts while returning to the initial
    // construction state.
    void activate(Renderer* renderer);

    ContextGuard() = delete;
    ContextGuard(const ContextGuard&) = delete;
    ContextGuard& operator=(const ContextGuard&) = delete;

   private:
    Renderer* _prevRenderer = nullptr;
    bool _doRestoreOnDelete = false;
  };

  virtual ~Renderer();

  virtual void initialize() = 0;

  // TODO(scb): For simple indexing purposes this Id works fine, but for API
  // interop and other features we should capture the various UUIDs for the
  // device. This will allow us to reproducably identify the device, and
  // in conjunction with the driver UUID be able to match offline cache
  // data (e.g. vulkan pipeline caches, compiler caches, etc), with specific
  // hardware and driver revisions. Will implement on my next refactor pass
  // on this class
  virtual int32_t getGpuId() const = 0;
  virtual bool queryDeviceCapability(const DeviceCapability cap) const = 0;

  // Get shader preamble strings
  virtual std::string getShaderTypeDefinesMacro() const = 0;
  virtual std::string getShaderExtensionStr() const = 0;

  // Context/thread management
  static Renderer* getCurrentThreadRenderer();
  bool isActiveOnCurrentThread();
  void makeInactive();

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

  void _makeActiveOnCurrentThread();

  virtual void _makeActiveOnCurrentThreadImpl() = 0;
  virtual void _makeInactiveImpl() = 0;

 private:
  static RendererId _rendererCreateCount;
  static std::mutex _currRendererMtx;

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
