#include "GfxInterop/InteropBufferFactory.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxInterop/InteropMapper/Drivers/GL/CudaGLInteropMapper.h"
#include "GfxInterop/InteropMapper/Drivers/Vulkan/CudaVulkanInteropMapper.h"
#include "GfxInterop/InteropMapper/UnsupportedMapperImpl.h"

namespace gfx {

namespace {

inline resource_ptr<BufferWrapper> create_source_buffer(
    ResourceManager& resource_mgr,
    BufferType buffer_type,
    std::string_view resource_tracking_string,
    const uint64_t num_bytes,
    BufferAccessType access_type,
    BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) {
  // NOTE: there's a split here between different createBuffer calls as a create buffer
  // with 0 bytes won't do any allocation, just do an initial setup of the resource, with
  // the idea that a later call to create/rebuild will do the allocation lazily, tho it
  // seems this could/should be done at a lower-level if the initial size is 0.
  if (num_bytes > 0) {
    return resource_mgr.createBuffer(
        buffer_type, resource_tracking_string, num_bytes, access_type, access_freq);
  } else {
    return resource_mgr.createBuffer(
        buffer_type, resource_tracking_string, access_type, access_freq);
  }
}

template <typename InteropMapperImpl>
inline std::pair<resource_ptr<BufferWrapper>, std::unique_ptr<InteropMapper>>
build_mappable_buffer_internals(ResourceManager& resource_mgr,
                                BufferType buffer_type,
                                std::string_view resource_tracking_string,
                                const uint64_t num_bytes) {
  auto const [access_type, access_freq] =
      InteropMapperImpl::generateSourceBufferAccessFlags();
  auto source_buffer = create_source_buffer(resource_mgr,
                                            buffer_type,
                                            resource_tracking_string,
                                            num_bytes,
                                            access_type,
                                            access_freq);

  // need to grab the ref explicitly here because otherwise it's lost with the std::move
  // in the following make_pair
  auto& source_buffer_ref = *source_buffer;
  return std::make_pair(std::move(source_buffer),
                        std::make_unique<InteropMapperImpl>(source_buffer_ref));
}

}  // namespace

std::unique_ptr<InteropMappableBuffer> InteropBufferFactory::createInteropMappableBuffer(
    ResourceManager& resource_mgr,
    BufferType buffer_type,
    std::string_view resource_tracking_string,
    const uint64_t num_bytes,
    const InteropType interop_type) {
  auto mappable_buffer = std::make_unique<InteropMappableBuffer>();
  auto const& device_ctx = resource_mgr.getDeviceContext();

  CHECK(interop_type != InteropType::kHostDevice) << "To be implemented";

  switch (device_ctx.getVendor()) {
    case DeviceVendor::kNvidia: {
#ifdef HAVE_CUDA
      switch (device_ctx.getDriverType()) {
        case DriverType::kOpenGL: {
#ifdef OMNISCI_GL
          std::tie(mappable_buffer->source_buffer_, mappable_buffer->interop_mapper_) =
              build_mappable_buffer_internals<CudaGLInteropMapper>(
                  resource_mgr, buffer_type, resource_tracking_string, num_bytes);
#else
          LOG(FATAL) << "OpenGL not supported";
#endif  // OMNISCI_GL
        } break;
        case DriverType::kVulkan:
#ifdef HAVE_VULKAN
          std::tie(mappable_buffer->source_buffer_, mappable_buffer->interop_mapper_) =
              build_mappable_buffer_internals<CudaVulkanInteropMapper>(
                  resource_mgr, buffer_type, resource_tracking_string, num_bytes);
#else
          LOG(FATAL) << "Vulkan not supported";
#endif  // HAVE_VULKAN
          break;
      }
#else
      // TODO(croot): should we just fallback to host-device interop?
      std::tie(mappable_buffer->source_buffer_, mappable_buffer->interop_mapper_) =
          build_mappable_buffer_internals<UnsupportedMapperImpl>(
              resource_mgr, buffer_type, resource_tracking_string, num_bytes);
#endif  // HAVE_CUDA
    } break;
    case DeviceVendor::kIntel:
    case DeviceVendor::kAMD:
    case DeviceVendor::kOther: {
      std::tie(mappable_buffer->source_buffer_, mappable_buffer->interop_mapper_) =
          build_mappable_buffer_internals<UnsupportedMapperImpl>(
              resource_mgr, buffer_type, resource_tracking_string, num_bytes);
    } break;
  }

  return mappable_buffer;
}

void InteropBufferFactory::destroyInteropMappableBuffer(
    ResourceManager& resource_mgr,
    std::unique_ptr<InteropMappableBuffer> mappable_buffer) {
  CHECK(mappable_buffer);
  CHECK(mappable_buffer->source_buffer_);
  CHECK_EQ(&mappable_buffer->source_buffer_->getDeviceContext().getResourceManager(),
           &resource_mgr);
  resource_mgr.destroyBuffer(std::move(mappable_buffer->source_buffer_));
}

std::unique_ptr<InteropMappedBuffer> InteropBufferFactory::mapBuffer(
    std::unique_ptr<InteropMappableBuffer>& mappable_buffer) {
  CHECK(mappable_buffer);
  CHECK(mappable_buffer->source_buffer_);

  auto mapped_buffer = std::make_unique<InteropMappedBuffer>();
  mapped_buffer->descriptor = mappable_buffer->interop_mapper_->map();

  // mappable_buffer is silently destroyed, but the important bits, the source buffer and
  // mapper are swapped with the mapped_buffer
  mapped_buffer->source_buffer_ = std::move(mappable_buffer->source_buffer_);
  mapped_buffer->interop_mapper_ = std::move(mappable_buffer->interop_mapper_);
  mappable_buffer.reset();

  return mapped_buffer;
}

std::unique_ptr<InteropMappableBuffer> InteropBufferFactory::unmapBuffer(
    std::unique_ptr<InteropMappedBuffer>& mapped_buffer) noexcept {
  CHECK(mapped_buffer);
  CHECK(mapped_buffer->source_buffer_);

  auto mappable_buffer = std::make_unique<InteropMappableBuffer>();

  mapped_buffer->interop_mapper_->unmap();

  // mapped_buffer is silently destroyed, but the important bits, the source buffer and
  // mapper are swapped with the mappable_buffer
  mappable_buffer->source_buffer_ = std::move(mapped_buffer->source_buffer_);
  mappable_buffer->interop_mapper_ = std::move(mapped_buffer->interop_mapper_);
  mapped_buffer.reset();

  return mappable_buffer;
}

}  // namespace gfx
