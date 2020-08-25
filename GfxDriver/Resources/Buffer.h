#pragma once

#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/Resource.h"
#include "GfxDriver/Types.h"

namespace gfx {

class Buffer : public Resource {
 public:
  explicit Buffer(const DeviceContext& device_ctx,
                  BufferType buffer_type,
                  BufferAccessType access_type,
                  BufferAccessFreq access_freq);
  Buffer() = delete;
  ~Buffer() override;

  ResourceHandle getResourceHandle() const final { return resource_handle_; }
  BufferType getType() const { return buffer_type_; }
  BufferAccessType getAccessType() const { return access_type_; }
  BufferAccessFreq getAccessFreq() const { return access_freq_; }
  inline bool isMappable() const {
    return access_type_ == BufferAccessType::kHostVisible;
  }

  virtual uint64_t getNumBytes() const = 0;

  virtual void create(const void* data, uint64_t num_bytes) = 0;
  virtual void rebuild(const void* data, uint64_t num_bytes) = 0;

  virtual void updateSubData(const void* data,
                             uint64_t num_bytes,
                             uint64_t byte_offset) = 0;

  virtual void markDirty() {}

 protected:
  BufferType buffer_type_;
  ResourceHandle resource_handle_;
  BufferAccessType access_type_;
  BufferAccessFreq access_freq_;
};

};  // namespace gfx
