#pragma once

#include "GfxDriver/Pipeline/BufferLayoutManager.h"
#include "GfxDriver/Resources/Buffer.h"
#include "GfxDriver/Resources/BufferLayout.h"
#include "GfxDriver/Resources/ResourcePtr.h"
#include "GfxDriver/Types.h"

namespace gfx {

class BufferWrapper {
 public:
  explicit BufferWrapper(resource_ptr<Buffer> buffer);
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
                       std::optional<LoggingCallback> oom_logging_cb = std::nullopt);
  void updateSubData(const void* data, uint64_t num_bytes, uint64_t byte_offset);
  void validateUsability(const char* filename, int lineno);
  bool isUsable() const;

  void getData(void* data, const uint64_t num_bytes) const;
  DeviceAddress getDeviceAddress() const;

  virtual void create(const void* data,
                      uint64_t num_bytes,
                      std::optional<LoggingCallback> oom_logging_cb = std::nullopt);
  virtual void markDirty();

  //
  // Layout
  //
  bool hasLayout() const;
  BufferLayoutManager* getLayoutManager() const;
  void createWithLayout(const void* data,
                        const uint64_t num_bytes,
                        const BufferLayoutShPtr& layout);
  virtual void updateSubDataWithLayout(const void* data,
                                       const uint64_t num_bytes,
                                       const uint64_t offset_bytes,
                                       const BufferLayoutShPtr& layout);

 private:
  resource_ptr<Buffer> buffer_;
  std::unique_ptr<BufferLayoutManager> layout_mgr_;

  friend class ResourceManager;
  friend class HostVisibleBufferWrapper;
  friend struct BufferWrapperInternalsAccessor;
};

}  // namespace gfx
