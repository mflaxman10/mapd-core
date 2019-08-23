#ifndef GFXDRIVER_DEVICE_CONTEXT_H_
#define GFXDRIVER_DEVICE_CONTEXT_H_

#include "Enums.h"
#include "Types.h"

#include "Colors/Types.h"
#include "Settings/RendererSettings.h"
#include "Settings/WindowSettings.h"
#include "ShaderCompiler/Types.h"

#include <mutex>
#include <vector>

namespace GfxDriver {

using Settings::RendererSettings;

class DeviceContext {
 public:
  // TODO(scb): Since Vulkan doesn't have any persistent state, it doesn't require the
  // same sort of activation / guard behavior. Ultimately this will need to be pushed
  // down into the GL layer, but that's not feasible yet.
  class ContextGuard {
   public:
    explicit ContextGuard(const DeviceContext* deviceCtx, bool doRestoreOnDelete = false);
    ~ContextGuard();

    // activate a different context but don't change any other state. Allows
    // sequential activation of multiple contexts while returning to the initial
    // construction state.
    void activate(const DeviceContext* deviceCtx);

    ContextGuard() = delete;
    ContextGuard(const ContextGuard&) = delete;
    ContextGuard& operator=(const ContextGuard&) = delete;

   private:
    const DeviceContext* _prevDeviceCtx = nullptr;
    bool _doRestoreOnDelete = false;
  };

  explicit DeviceContext(const BaseDriver& driver, const RendererSettings& settings);
  virtual ~DeviceContext();

  virtual DeviceId getGpuId() const = 0;

  virtual ResourceManager& getResourceManager() const = 0;

  // Context/thread management
  static DeviceContext* getCurrentThreadDevice();
  bool isActiveOnCurrentThread() const;
  void makeInactive();

  // System accessors
  const bool queryDriverCapability(const DriverCapability flag) const;

  // TODO(scb): Move these to a rasterizer state controlling class
  virtual void setClearColor(const ColorRGBA& color) const = 0;
  virtual void setClearColor(const std::array<float, 4>& color) const = 0;
  virtual void setClearColor(const float r,
                             const float g,
                             const float b,
                             const float a) const = 0;
  virtual void setClearDepth(const float depth) const = 0;

  virtual void clearColor() const = 0;
  virtual void clearDepth() const = 0;
  virtual void clearAll() const = 0;

  // API-specific factories
  virtual PrimitiveAssemblyUqPtr createPrimitiveAssembly() const = 0;

  DeviceContext() = delete;
  DeviceContext(const DeviceContext&) = delete;
  DeviceContext& operator=(const DeviceContext&) = delete;

 protected:
  const BaseDriver& driver_;
  RendererSettings _settings;

  void _makeActiveOnCurrentThread();

  virtual void _makeActiveOnCurrentThreadImpl() = 0;
  virtual void _makeInactiveImpl() = 0;

 private:
  static std::mutex _currDeviceCtxMutex;

  virtual void _createResourceManager(const ShaderManager& shaderMgr) = 0;

  friend class BaseDriver;
  friend class DriverInstance;
};

}  // namespace GfxDriver

#endif  // GFXDRIVER_DEVICE_CONTEXT_H_
