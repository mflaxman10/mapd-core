#include "GfxInterop/InteropMapper/InteropMapper.h"

#include "GfxDriver/DeviceContext.h"

namespace gfx {

InteropMapper::InteropMapper(BufferWrapper& source_buffer)
    : source_buffer_(source_buffer), is_mapped_(false) {}

DeviceId InteropMapper::getDeviceId() const {
  return source_buffer_.getDeviceContext().getGpuId();
}

const DeviceContext& InteropMapper::getDeviceContext() const {
  return source_buffer_.getDeviceContext();
}

InteropMappedBufferDescriptor InteropMapper::map() {
  CHECK(!isMapped());
  auto mapped_handle = mapImpl();
  is_mapped_ = true;
  return mapped_handle;
}

void InteropMapper::unmap() noexcept {
  CHECK(isMapped());
  unmapImpl();
  is_mapped_ = false;
}

}  // namespace gfx
