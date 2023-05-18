#include "GfxDriver/Resources/BufferWrapper.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Resources/Buffer.h"
#include "GfxDriver/Resources/ResourceManager.h"

namespace gfx {

const DeviceContext& BufferWrapper::getDeviceContext() const {
  CHECK(buffer_);
  return buffer_->getDeviceContext();
}

const Buffer& BufferWrapper::getBuffer() const {
  CHECK(buffer_);
  return *buffer_;
}

BufferType BufferWrapper::getType() const {
  CHECK(buffer_);
  return buffer_->getType();
}

ResourceType BufferWrapper::getResourceType() const {
  CHECK(buffer_);
  return buffer_->getResourceType();
}

ResourceHandle BufferWrapper::getResourceHandle() const {
  CHECK(buffer_);
  return buffer_->getResourceHandle();
}

BufferAccessType BufferWrapper::getAccessType() const {
  CHECK(buffer_);
  return buffer_->getAccessType();
}

bool BufferWrapper::isMappable() const {
  CHECK(buffer_);
  return buffer_->isMappable();
}

const ResourceTrackingData& BufferWrapper::getTrackingData() const {
  CHECK(buffer_);
  return buffer_->getTrackingData();
}

uint64_t BufferWrapper::getNumBytes() const {
  CHECK(buffer_);
  return buffer_->getNumBytes();
}

void BufferWrapper::markDirty() {
  CHECK(buffer_);
  buffer_->markDirty();
}

void BufferWrapper::validateUsability(const char* filename, int lineno) {
  CHECK(buffer_);
  buffer_->validateUsability(filename, lineno);
}

bool BufferWrapper::isUsable() const {
  CHECK(buffer_);
  return buffer_->isUsable();
}

void BufferWrapper::rebuild(const void* data,
                            uint64_t num_bytes,
                            std::optional<oom_logging_callback> oom_logging_cb) {
  CHECK(buffer_);
  buffer_->rebuild(data, num_bytes, oom_logging_cb);
}

void BufferWrapper::create(const void* data,
                           uint64_t num_bytes,
                           std::optional<oom_logging_callback> oom_logging_cb) {
  CHECK(buffer_);
  buffer_->create(data, num_bytes, oom_logging_cb);
}

void BufferWrapper::updateSubData(const void* data,
                                  uint64_t num_bytes,
                                  uint64_t byte_offset) {
  CHECK(buffer_);
  buffer_->updateSubData(data, num_bytes, byte_offset);
}

void BufferWrapper::getData(void* data, const uint64_t num_bytes) const {
  CHECK(buffer_);
  buffer_->getData(data, num_bytes);
}

DeviceAddress BufferWrapper::getDeviceAddress() const {
  CHECK(buffer_);
  return buffer_->getDeviceAddress();
}

}  // namespace gfx
