#pragma once

#include "GfxDriver/Drivers/GL/Resources/GLResource.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Resources/Buffer.h"

namespace gfx {
namespace GL {

class GLBaseBuffer : public Buffer {
 public:
  explicit GLBaseBuffer(const DeviceContext& device_ctx,
                        BufferType buffer_type,
                        BufferAccessType access_type = BufferAccessType::kHostVisible,
                        BufferAccessFreq access_freq = BufferAccessFreq::kStatic);
  explicit GLBaseBuffer(const DeviceContext& device_ctx,
                        BufferType buffer_type,
                        uint64_t num_bytes,
                        BufferAccessType access_type = BufferAccessType::kHostVisible,
                        BufferAccessFreq access_freq = BufferAccessFreq::kStatic);
  ~GLBaseBuffer() override;

  virtual uint64_t getNumBytes() const override { return num_bytes_; }

  virtual void create(const void* data, uint64_t num_bytes) override;
  virtual void rebuild(const void* data, uint64_t num_bytes) override;

  // Dynamic buffers only
  virtual void updateSubData(const void* data,
                             uint64_t num_bytes,
                             uint64_t byte_offset) override;

 protected:
  void initResource();

  void cleanupResourceBase() override;
  void makeEmpty() override;

  gl::GLbitfield usage_;
  uint64_t num_bytes_;

  friend class GLHostVisibleBufferWrapper;
};

}  // namespace GL
}  // namespace gfx
