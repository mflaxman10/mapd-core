#pragma once

#include <mutex>
#include <vector>

#include <boost/noncopyable.hpp>

#include "GfxDriver/Colors/Types.h"
#include "GfxDriver/DeviceLimits.h"
#include "GfxDriver/Enums.h"
#include "GfxDriver/Objects/Viewport.h"
#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/ShaderCompiler/Types.h"
#include "GfxDriver/Types.h"
#include "Shared/uuid.h"

namespace gfx {

class DeviceContext : boost::noncopyable {
 public:
  // TODO(scb): Since Vulkan doesn't have any persistent state, it doesn't require the
  // same sort of activation / guard behavior. Ultimately this will need to be pushed
  // down into the GL layer, but that's not feasible yet.
  class ContextGuard : boost::noncopyable {
   public:
    explicit ContextGuard(const DeviceContext* device_context,
                          bool do_restore_on_delete = false);
    ContextGuard() = delete;
    ~ContextGuard();

    // activate a different context but don't change any other state. Allows
    // sequential activation of multiple contexts while returning to the initial
    // construction state.
    void activate(const DeviceContext* device_context);

   private:
    const DeviceContext* prev_device_context_ = nullptr;
    bool do_restore_on_delete_ = false;
  };

  explicit DeviceContext(const BaseDriver& driver);
  DeviceContext() = delete;
  virtual ~DeviceContext();

  // Cuda ID (ignores start_gpu, respects CUDA_VISIBLE_DEVICES)
  virtual const DeviceId getGpuId() const = 0;

  // Physcial device UUID
  virtual const omnisci::UUID& getGpuUUID() const = 0;

  virtual ResourceManager& getResourceManager() const = 0;

  // Context/thread management
  static DeviceContext* getCurrentThreadDevice();
  bool isActiveOnCurrentThread() const;
  void makeInactive();

  // System accessors
  const bool queryDriverCapability(const DriverCapability flag) const;

  // Device Limits
  virtual const DeviceLimits& getLimits() const = 0;

  // Formats
  virtual const bool isPixelFormatSupported(PixelFormat pixel_format) const = 0;

  // Clear attachments
  virtual void clearColorAttachment(float r, float g, float b, float a) const = 0;
  virtual void clearDepthAttachment(float depth) const = 0;
  virtual void clearStencilAttachment(const int32_t stencil) const = 0;

  // clear color, depth and stencil to 0.0 (API can be added to specify values if future
  // need arises)
  virtual void clearAttachmentsToZero() const = 0;

  // Viewport
  virtual Objects::Viewport getViewport() const = 0;

 protected:
  const BaseDriver& driver_;

  void makeActiveOnCurrentThread();

  virtual void makeActiveOnCurrentThreadImpl() = 0;
  virtual void makeInactiveImpl() = 0;

 private:
  static std::mutex device_context_mutex_;

  virtual void createResourceManager(const ShaderManager& shader_mgr) = 0;

  friend class BaseDriver;
  friend class DriverInstance;
};

}  // namespace gfx
