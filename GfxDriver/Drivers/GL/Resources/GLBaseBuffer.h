#pragma once

#include "GfxDriver/Drivers/GL/Resources/GLResource.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Resources/Buffer.h"

namespace gfx {
namespace GL {

class GLBaseBuffer : public Buffer {
 public:
  explicit GLBaseBuffer(const DeviceContext& device_ctx,
                        std::string_view resource_tracking_string,
                        const BufferCreateInfo& create_info);
  ~GLBaseBuffer() override;

  virtual void create(const void* data, uint64_t num_bytes) override;
  virtual void rebuild(const void* data, uint64_t num_bytes) override;

  uint64_t getGpuAllocationSize() const override;

  // Dynamic buffers only
  virtual void updateSubData(const void* data,
                             uint64_t num_bytes,
                             uint64_t byte_offset) override;

  void getData(void* data, const uint64_t num_bytes) final;

 protected:
  void initResource();

  void cleanupResourceBase() override;
  void makeEmpty() override;

  gl::GLbitfield usage_;

  friend class GLHostVisibleBufferWrapper;
};

}  // namespace GL
}  // namespace gfx
