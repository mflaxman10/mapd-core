#include "GfxInterop/InteropMapper/InteropMapper.h"

#include "GfxDriver/DeviceContext.h"

namespace gfx {

InteropMapper::InteropMapper(resource_ptr<BufferWrapper>&& source_buffer)
    : source_buffer_(std::move(source_buffer)), is_mapped_(false) {}

DeviceId InteropMapper::getDeviceId() const {
  return getSourceBuffer().getDeviceContext().getGpuId();
}

const DeviceContext& InteropMapper::getDeviceContext() const {
  return getSourceBuffer().getDeviceContext();
}

BufferWrapper& InteropMapper::getSourceBuffer() {
  // doing this const-cast trick in case the const version of getSourceBuffer is
  // overridden.
  return const_cast<BufferWrapper&>(
      static_cast<const InteropMapper&>(*this).getSourceBuffer());
}

const BufferWrapper& InteropMapper::getSourceBuffer() const {
  CHECK(source_buffer_);
  return *source_buffer_;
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
