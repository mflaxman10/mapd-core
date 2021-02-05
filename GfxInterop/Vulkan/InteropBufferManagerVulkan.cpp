#include "GfxInterop/Vulkan/InteropBufferManagerVulkan.h"

#ifdef HAVE_CUDA
#include "GfxInterop/Vulkan/CudaVulkanInteropMapper.h"
#endif  // HAVE_CUDA

#include "GfxInterop/UnstagedHostDeviceMapper.h"
#include "GfxInterop/UnsupportedMapperImpl.h"
#include "GfxInterop/Utils/BuildMappableBufferInternals.h"
#include "GfxInterop/Vulkan/StagedHostDeviceMapper.h"

namespace gfx {
std::unique_ptr<InteropMapper>
InteropBufferManagerVulkan::createInteropMappableBufferImpl(
    std::string_view resource_tracking_string,
    const InteropBufferCreateInfo& create_info,
    const DeviceContext& device_ctx) {
  auto& resource_mgr = device_ctx.getResourceManager();

  switch (create_info.interop_type) {
    case InteropType::kHostDevice: {
      // TODO(croot): need more introspection here. Staged host/device interop should
      // only be done with discrete cards. igpu should use unstaged.
      return build_mappable_buffer_internals<StagedHostDeviceMapper>(
          resource_mgr, resource_tracking_string, create_info);
    } break;
    case InteropType::kExternalProprietaryApi: {
      switch (device_ctx.getVendor()) {
        case DeviceVendor::kNvidia: {
#ifdef HAVE_CUDA
          return build_mappable_buffer_internals<CudaVulkanInteropMapper>(
              resource_mgr, resource_tracking_string, create_info);
#else
          // TODO(croot): should we just fallback to host-device interop?
          return build_mappable_buffer_internals<UnsupportedMapperImpl>(
              resource_mgr, resource_tracking_string, create_info);
#endif  // HAVE_CUDA
        } break;
        case DeviceVendor::kIntel:
        case DeviceVendor::kAMD:
        case DeviceVendor::kOther: {
          return build_mappable_buffer_internals<UnsupportedMapperImpl>(
              resource_mgr, resource_tracking_string, create_info);
        } break;
      }
    } break;
  }

  UNREACHABLE();
  return std::unique_ptr<InteropMapper>();
}

}  // namespace gfx
