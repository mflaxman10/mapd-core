#include "GfxInterop/UnstagedHostDeviceMapper.h"

#include "GfxDriver/Resources/HostVisibleBufferWrapper.h"
#include "GfxDriver/Resources/ResourceManager.h"

namespace gfx {

UnstagedHostDeviceMapper::UnstagedHostDeviceMapper(BufferWrapperUqPtr&& source_buffer,
                                                   ResourceManager& resource_mgr)
    : InteropMapper(std::move(source_buffer)), resource_mgr_(resource_mgr) {}

const BufferWrapper& UnstagedHostDeviceMapper::getSourceBuffer() const {
  if (host_visible_source_buffer_) {
    return host_visible_source_buffer_->getSourceBufferWrapper();
  }
  return InteropMapper::getSourceBuffer();
}

InteropMappedBufferDescriptor UnstagedHostDeviceMapper::mapImpl() {
  CHECK(!host_visible_source_buffer_);
  InteropMappedBufferDescriptor mapped_descriptor{nullptr, source_buffer_->getNumBytes()};

  host_visible_source_buffer_ =
      resource_mgr_.convertToHostVisibleBuffer(std::move(source_buffer_));
  host_visible_source_buffer_->map(reinterpret_cast<void**>(&mapped_descriptor.handle));

  return mapped_descriptor;
}

void UnstagedHostDeviceMapper::unmapImpl() noexcept {
  CHECK(host_visible_source_buffer_);
  host_visible_source_buffer_->unmap();
  source_buffer_ = host_visible_source_buffer_->releaseSourceBuffer();
  resource_mgr_.destroyHostVisibleBuffer(std::move(host_visible_source_buffer_));
}

}  // namespace gfx
