#pragma once

#include "GfxDriver/Enums.h"
#include "GfxDriver/Resources/Resource.h"
#include "GfxDriver/Types.h"

namespace GfxDriver {

class Buffer : public Resource {
 public:
  explicit Buffer(const DeviceContext& deviceCtx,
                  ResourceType rsrcType,
                  BufferType bufferType);
  Buffer() = delete;
  ~Buffer() override;

  ResourceHandle getResourceHandle() const final { return resource_handle_; }
  BufferType getType() const { return buffer_type_; }

  virtual uint64_t getNumBytes() const = 0;

  virtual void create(const void* data, uint64_t numBytes) = 0;
  virtual void rebuild(const void* data, uint64_t numBytes) = 0;

  virtual void updateSubData(const void* data,
                             uint64_t numBytes,
                             uint64_t byteOffset) = 0;

 protected:
  BufferType buffer_type_;
  ResourceHandle resource_handle_;
};

};  // namespace GfxDriver
