#include "GfxInterop/InteropBufferManager.h"

#include "GfxDriver/DeviceContext.h"

#ifdef HAVE_CUDA
#ifdef OMNISCI_GL
#include "GfxInterop/InteropMapper/Drivers/GL/CudaGLInteropMapper.h"
#endif  // OMNISCI_GL

#ifdef HAVE_VULKAN
#include "GfxInterop/InteropMapper/Drivers/Vulkan/CudaVulkanInteropMapper.h"
#endif  // HAVE_VULKAN
#endif  // HAVE_CUDA

#ifdef HAVE_VULKAN
#include "GfxInterop/InteropMapper/Drivers/Vulkan/StagedHostDeviceMapper.h"
#endif  // HAVE_VULKAN

#include "GfxInterop/InteropMapper/UnstagedHostDeviceMapper.h"
#include "GfxInterop/InteropMapper/UnsupportedMapperImpl.h"

namespace gfx {

namespace {

template <typename InteropMapperImpl, typename... Args>
inline std::unique_ptr<InteropMapper> build_mappable_buffer_internals(
    ResourceManager& resource_mgr,
    std::string_view resource_tracking_string,
    // NOTE: passing create_info by value to make a copy as we'll make modifications to it
    // here. For instance, the access_type/access_freq can vary depending on the interop
    // type.
    BufferCreateInfo create_info,
    Args&&... args) {
  InteropMapperImpl::modifySourceBufferCreateInfo(create_info);
  return std::make_unique<InteropMapperImpl>(
      resource_mgr.createBuffer(resource_tracking_string, create_info),
      std::forward<Args>(args)...);
}

}  // namespace

InteropBufferManager::InteropBufferManager(DeviceContext& device_ctx)
    : device_ctx_(device_ctx) {}

std::unique_ptr<InteropMappableBuffer> InteropBufferManager::createInteropMappableBuffer(
    std::string_view resource_tracking_string,
    const InteropBufferCreateInfo& create_info) {
  auto& resource_mgr = device_ctx_.getResourceManager();
  auto mappable_buffer = std::make_unique<InteropMappableBuffer>();

  switch (create_info.interop_type) {
    case InteropType::kHostDevice: {
      if (device_ctx_.getDriverType() == DriverType::kVulkan) {
        // TODO(croot): need more introspection here. Staged host/device interop should
        // only be done with discrete cards. igpu should use unstaged.
#ifdef HAVE_VULKAN
        mappable_buffer->interop_mapper_ =
            build_mappable_buffer_internals<StagedHostDeviceMapper>(
                resource_mgr, resource_tracking_string, create_info);
#else
        LOG(FATAL) << "Vulkan not supported";
#endif  // HAVE_VULKAN
      } else {
        // NOTE: resource_mgr being passed as an argument twice looks odd, but the second
        // one is forwarded to the UnstagedHostDeviceMapper constructor. Not sure there's
        // a great way to avert that other than making a build_mappable_buffer_internals
        // specialization for UnstagedHostDeviceMapper
        mappable_buffer->interop_mapper_ =
            build_mappable_buffer_internals<UnstagedHostDeviceMapper>(
                resource_mgr, resource_tracking_string, create_info, resource_mgr);
      }
    } break;
    case InteropType::kExternalProprietaryApi: {
      switch (device_ctx_.getVendor()) {
        case DeviceVendor::kNvidia: {
#ifdef HAVE_CUDA
          switch (device_ctx_.getDriverType()) {
            case DriverType::kOpenGL: {
#ifdef OMNISCI_GL
              mappable_buffer->interop_mapper_ =
                  build_mappable_buffer_internals<CudaGLInteropMapper>(
                      resource_mgr, resource_tracking_string, create_info);
#else
              LOG(FATAL) << "OpenGL not supported";
#endif  // OMNISCI_GL
            } break;
            case DriverType::kVulkan:
#ifdef HAVE_VULKAN
              mappable_buffer->interop_mapper_ =
                  build_mappable_buffer_internals<CudaVulkanInteropMapper>(
                      resource_mgr, resource_tracking_string, create_info);
#else
              LOG(FATAL) << "Vulkan not supported";
#endif  // HAVE_VULKAN
              break;
          }
#else
          // TODO(croot): should we just fallback to host-device interop?
          mappable_buffer->interop_mapper_ =
              build_mappable_buffer_internals<UnsupportedMapperImpl>(
                  resource_mgr, resource_tracking_string, create_info);
#endif  // HAVE_CUDA
        } break;
        case DeviceVendor::kIntel:
        case DeviceVendor::kAMD:
        case DeviceVendor::kOther: {
          mappable_buffer->interop_mapper_ =
              build_mappable_buffer_internals<UnsupportedMapperImpl>(
                  resource_mgr, resource_tracking_string, create_info);
        } break;
      }
    } break;
  }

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
std::unique_ptr<InteropBufferManager> InteropBufferManager::createInteropBufferManager(
    DeviceContext& device_ctx) {
  if (device_ctx.getDriverType() == DriverType::kVulkan) {
#ifdef HAVE_VULKAN
    return std::make_unique<VulkanInteropBufferManager>(device_ctx);
#else
    LOG(FATAL) << "Vulkan not supported";
#endif  // HAVE_VULKAN
  } else {
    return std::make_unique<GLInteropBufferManager>(device_ctx);
  }
}

VulkanInteropBufferManager::VulkanInteropBufferManager(DeviceContext& device_ctx)
    : InteropBufferManager(device_ctx) {}

GLInteropBufferManager::GLInteropBufferManager(DeviceContext& device_ctx)
    : InteropBufferManager(device_ctx) {}
}  // namespace gfx
