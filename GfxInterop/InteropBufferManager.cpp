#include "GfxInterop/InteropBufferManager.h"

#include "GfxDriver/DeviceContext.h"

#ifdef OMNISCI_GL
#include "GfxInterop/GL/InteropBufferManagerGL.h"
#endif  // OMNISCI_GL

#ifdef HAVE_VULKAN
#include "GfxInterop/Vulkan/InteropBufferManagerVulkan.h"
#endif  // HAVE_VULKAN

#include "GfxInterop/UnstagedHostDeviceMapper.h"

namespace gfx {

std::unique_ptr<InteropBufferManager> InteropBufferManager::createInteropBufferManager(
    DeviceContext& device_ctx) {
  if (device_ctx.getDriverType() == DriverType::kVulkan) {
#ifdef HAVE_VULKAN
    return std::make_unique<InteropBufferManagerVulkan>(device_ctx);
#else
    LOG(FATAL) << "Vulkan not supported";
#endif  // HAVE_VULKAN
  } else {
#ifdef OMNISCI_GL
    return std::make_unique<InteropBufferManagerGL>(device_ctx);
#else
    LOG(FATAL) << "OpenGL not supported";
#endif  // OMNISCI_GL
  }
  UNREACHABLE();
  return nullptr;
}

InteropBufferManager::InteropBufferManager(DeviceContext& device_ctx)
    : device_ctx_(device_ctx) {}

std::unique_ptr<InteropMappableBuffer> InteropBufferManager::createInteropMappableBuffer(
    std::string_view resource_tracking_string,
    const InteropBufferCreateInfo& create_info) {
  auto mappable_buffer = std::make_unique<InteropMappableBuffer>();

  mappable_buffer->interop_mapper_ =
      createInteropMappableBufferImpl(resource_tracking_string, create_info, device_ctx_);

  return mappable_buffer;
}

void InteropBufferManager::destroyInteropMappableBuffer(
    std::unique_ptr<InteropMappableBuffer> mappable_buffer) {
  CHECK(mappable_buffer);
  auto& resource_mgr_ = device_ctx_.getResourceManager();
  CHECK(mappable_buffer->interop_mapper_);
  CHECK(mappable_buffer->interop_mapper_->source_buffer_);
  CHECK_EQ(&mappable_buffer->interop_mapper_->source_buffer_->getDeviceContext()
                .getResourceManager(),
           &resource_mgr_);
  resource_mgr_.destroyBuffer(
      std::move(mappable_buffer->interop_mapper_->source_buffer_));
}

std::unique_ptr<InteropMappedBuffer> InteropBufferManager::mapBuffer(
    std::unique_ptr<InteropMappableBuffer>& mappable_buffer) {
  CHECK(mappable_buffer);
  CHECK(mappable_buffer->interop_mapper_);

  auto mapped_buffer = std::make_unique<InteropMappedBuffer>();
  mapped_buffer->descriptor = mappable_buffer->interop_mapper_->map();

  // mappable_buffer is silently destroyed, but the mapper is swapped with the
  // mapped_buffer
  mapped_buffer->interop_mapper_ = std::move(mappable_buffer->interop_mapper_);
  mappable_buffer.reset();

  return mapped_buffer;
}

std::unique_ptr<InteropMappableBuffer> InteropBufferManager::unmapBuffer(
    std::unique_ptr<InteropMappedBuffer>& mapped_buffer) noexcept {
  CHECK(mapped_buffer);
  CHECK(mapped_buffer->interop_mapper_);

  auto mappable_buffer = std::make_unique<InteropMappableBuffer>();

  mapped_buffer->interop_mapper_->unmap();

  // mapped_buffer is silently destroyed, but the mapper is swapped with the
  // mappable_buffer
  mappable_buffer->interop_mapper_ = std::move(mapped_buffer->interop_mapper_);
  mapped_buffer.reset();

  return mappable_buffer;
}

}  // namespace gfx
