#pragma once

#include "GfxDriver/Drivers/GL/Resources/GLBaseBuffer.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Pipeline/LayoutManager.h"
#include "GfxDriver/Resources/BufferLayout.h"

namespace GfxDriver {
namespace GL {

class GLLayoutBuffer : public GLBaseBuffer {
 public:
  explicit GLLayoutBuffer(const DeviceContext& device_ctx,
                          ResourceType rsrc_type,
                          BufferType type,
                          BufferAccessType access_type = BufferAccessType::kHostVisible,
                          BufferAccessFreq access_freq = BufferAccessFreq::kStatic)
      : GLBaseBuffer(device_ctx, rsrc_type, type, access_type, access_freq)
      , layout_mgr_(std::make_unique<LayoutManager>(*this)) {}

  explicit GLLayoutBuffer(const DeviceContext& device_ctx,
                          ResourceType rsrc_type,
                          BufferType type,
                          uint64_t num_bytes = 0ULL,
                          BufferAccessType access_type = BufferAccessType::kHostVisible,
                          BufferAccessFreq access_freq = BufferAccessFreq::kStatic)
      : GLBaseBuffer(device_ctx, rsrc_type, type, access_type, access_freq)
      , layout_mgr_(std::make_unique<LayoutManager>(*this)) {
    GLBaseBuffer::create(nullptr, num_bytes);
  }

  LayoutManager& getLayoutManager() { return *layout_mgr_; }
  const LayoutManager& getLayoutManager() const { return *layout_mgr_; }

  void makeEmpty() override;

  virtual void create(const void* data,
                      const uint64_t num_bytes,
                      const BufferLayoutShPtr& layout);

  virtual void updateSubData(const void* data,
                             const uint64_t num_bytes,
                             const uint64_t offset_bytes,
                             const BufferLayoutShPtr& layout);

 private:
  std::unique_ptr<LayoutManager> layout_mgr_;

  // squash function hiding warning from NVCC
  // @TODO(se/cr/sb) find a better solution unless moot
  using GLBaseBuffer::create;
  using GLBaseBuffer::updateSubData;
};

}  // namespace GL
}  // namespace GfxDriver
