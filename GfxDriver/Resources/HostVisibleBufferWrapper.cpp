#include "GfxDriver/Resources/HostVisibleBufferWrapper.h"

namespace gfx {

HostVisibleBufferWrapper::HostVisibleBufferWrapper(
    resource_ptr<BufferWrapper> source_buffer_wrapper)
    : source_buffer_wrapper_(std::move(source_buffer_wrapper)), is_mapped_(false) {
  CHECK_EQ(source_buffer_wrapper_->getAccessType(), BufferAccessType::kHostVisible);
}

resource_ptr<BufferWrapper>&& HostVisibleBufferWrapper::releaseSourceBuffer() {
  CHECK(!is_mapped_) << "can only release an unmapped buffer";

  // NOTE: source_buffer_wrapper_ should be nulled by stl after the move.
  return std::move(source_buffer_wrapper_);
}

const BufferWrapper& HostVisibleBufferWrapper::getSourceBufferWrapper() const {
  CHECK(source_buffer_wrapper_) << "Source buffer is invalid. It was already released.";
  return *source_buffer_wrapper_;
}

Buffer& HostVisibleBufferWrapper::getSourceBuffer() {
  CHECK(source_buffer_wrapper_)
      << "Source buffer wrapper is invalid. It was already released";
  CHECK(source_buffer_wrapper_->buffer_)
      << "Source buffer is invalid. It was already destroyed";
  return *(source_buffer_wrapper_->buffer_);
}

}  // namespace gfx
