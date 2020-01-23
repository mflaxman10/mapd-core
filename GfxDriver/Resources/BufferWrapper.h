#pragma once

#include "GfxDriver/Types.h"
#include "Shared/ShapeDrawData.h"

namespace GfxDriver {

class BufferWrapper {
 public:
  explicit BufferWrapper(Buffer* buffer) : buffer_(buffer) {}
  BufferWrapper() = delete;
  virtual ~BufferWrapper() = default;

  const DeviceContext& getDeviceContext() const;
  BufferType getType() const;
  ResourceType getResourceType() const;
  ResourceHandle getResourceHandle() const;
  const ResourceTrackingData& getTrackingData() const;

  uint64_t getNumBytes() const;
  void rebuild(const void* data, uint64_t num_bytes);
  void updateSubData(const void* data, uint64_t num_bytes, uint64_t byte_offset);
  void validateUsability(const char* filename, int lineno);
  bool isUsable() const;

  virtual void create(const void* data, uint64_t num_bytes);
  virtual void makeEmpty();
  virtual void cleanupResource();
  virtual void markDirty();

 private:
  Buffer* buffer_;

  friend ResourceManager;
};

}  // namespace GfxDriver
