#include "GfxDriver/Resources/LayoutBuffer.h"

namespace gfx {

LayoutBuffer::LayoutBuffer(resource_ptr<Buffer> buffer)
    : BufferWrapper(std::move(buffer))
    , layout_mgr_(std::make_unique<BufferLayoutManager>(*this)) {}

BufferLayoutManager& LayoutBuffer::getLayoutManager() const {
  return *layout_mgr_;
}

void LayoutBuffer::makeEmpty() {
  BufferWrapper::makeEmpty();
  getLayoutManager().deleteAllBufferLayouts();
}

void LayoutBuffer::createWithLayout(const void* data,
                                    const uint64_t num_bytes,
                                    const BufferLayoutShPtr& layout) {
  BufferWrapper::create(data, num_bytes);
  if (layout) {
    // this only happens with (you guessed it) Legacy Symbol
    getLayoutManager().deleteBufferLayoutsExcept(layout);
    getLayoutManager().updateBufferLayouts(layout, num_bytes, 0);
  } else {
    getLayoutManager().deleteAllBufferLayouts();
  }
}

void LayoutBuffer::updateSubDataWithLayout(const void* data,
                                           const uint64_t num_bytes,
                                           const uint64_t offset_bytes,
                                           const BufferLayoutShPtr& layout) {
  auto& layout_mgr = getLayoutManager();
  layout_mgr.validateBufferLayout(num_bytes, offset_bytes, layout);
  BufferWrapper::updateSubData(data, num_bytes, offset_bytes);
  if (layout) {
    layout_mgr.updateBufferLayouts(layout, num_bytes, offset_bytes);
  } else {
    CHECK_EQ(layout_mgr.getNumBufferLayouts(), size_t(0));
  }
}

}  // namespace gfx
