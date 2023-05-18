#pragma once

#include "GfxDriver/Resources/Buffer.h"
#include "GfxDriver/Resources/ResourcePtr.h"
#include "GfxDriver/Types.h"
#include "Shared/ShapeDrawData.h"

namespace gfx {

class BufferWrapper {
 public:
  explicit BufferWrapper(resource_ptr<Buffer> buffer) : buffer_(std::move(buffer)) {}
  BufferWrapper() = delete;
  virtual ~BufferWrapper() = default;

  const DeviceContext& getDeviceContext() const;
  const Buffer& getBuffer() const;
  BufferType getType() const;
  ResourceType getResourceType() const;
  ResourceHandle getResourceHandle() const;
  BufferAccessType getAccessType() const;
  bool isMappable() const;
  const ResourceTrackingData& getTrackingData() const;

  uint64_t getNumBytes() const;

  virtual void rebuild(const void* data,
                       uint64_t num_bytes,
                       std::optional<oom_logging_callback> oom_logging_cb = std::nullopt);
  void updateSubData(const void* data, uint64_t num_bytes, uint64_t byte_offset);
  void validateUsability(const char* filename, int lineno);
  bool isUsable() const;

  void getData(void* data, const uint64_t num_bytes) const;
  DeviceAddress getDeviceAddress() const;

  virtual void create(const void* data,
                      uint64_t num_bytes,
                      std::optional<oom_logging_callback> oom_logging_cb = std::nullopt);
  virtual void markDirty();

 private:
  resource_ptr<Buffer> buffer_;

  friend class ResourceManager;
  friend class HostVisibleBufferWrapper;
  friend struct BufferWrapperInternalsAccessor;
};

}  // namespace gfx
