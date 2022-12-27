#include "GfxInterop/Vulkan/StagedHostDeviceMapper.h"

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

StagedHostDeviceMapper::StagedHostDeviceMapper(BufferWrapperUqPtr&& source_buffer)
    : InteropMapper(std::move(source_buffer))
    , staging_context_(get_staging_context(getDeviceContext()))
    , staging_data_(nullptr) {}

InteropMappedBufferDescriptor StagedHostDeviceMapper::mapImpl() {
  InteropMappedBufferDescriptor mapped_descriptor{nullptr, source_buffer_->getNumBytes()};
  staging_data_ = staging_context_.acquireStagingBuffer(mapped_descriptor.num_bytes);
  mapped_descriptor.handle = reinterpret_cast<int8_t*>(staging_data_);
  return mapped_descriptor;
}

void StagedHostDeviceMapper::unmapImpl() noexcept {
  CHECK(staging_data_);
  staging_context_.releaseStagingBuffer(&getUnderlyingBuffer(*source_buffer_), 0);
  staging_data_ = nullptr;
}

}  // namespace gfx
