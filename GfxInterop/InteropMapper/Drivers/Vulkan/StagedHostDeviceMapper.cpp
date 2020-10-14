#include "GfxInterop/InteropMapper/Drivers/Vulkan/StagedHostDeviceMapper.h"

#include "GfxDriver/Drivers/Vulkan/Resources/VulkanHostVisibleBufferWrapper.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Resources/ResourceManager.h"

namespace gfx {

namespace {
StagingContext& get_staging_context(const DeviceContext& device_context) {
  VulkanDeviceContext& vk_device =
      static_cast<VulkanDeviceContext&>(*const_cast<DeviceContext*>(&device_context));
  return vk_device.getStagingContext();
}
}  // namespace

StagedHostDeviceMapper::StagedHostDeviceMapper(
    resource_ptr<BufferWrapper>&& source_buffer)
    : InteropMapper(std::move(source_buffer))
    , staging_context_(get_staging_context(getDeviceContext()))
    , staging_buffer_(nullptr) {}

InteropMappedBufferDescriptor StagedHostDeviceMapper::mapImpl() {
  InteropMappedBufferDescriptor mapped_descriptor{nullptr, source_buffer_->getNumBytes()};
  staging_buffer_ = static_cast<VulkanBaseBuffer*>(
      staging_context_.acquireStagingBuffer(mapped_descriptor.num_bytes));
  CHECK(staging_buffer_);
  VulkanHostVisibleBufferWrapper::mapImpl(
      *staging_buffer_, reinterpret_cast<void**>(&mapped_descriptor.handle));

  return mapped_descriptor;
}

void StagedHostDeviceMapper::unmapImpl() noexcept {
  CHECK(staging_buffer_);
  VulkanHostVisibleBufferWrapper::unmapImpl(*staging_buffer_);
  staging_context_.releaseStagingBuffer(&getUnderlyingBuffer(*source_buffer_));
  staging_buffer_ = nullptr;
}

}  // namespace gfx
