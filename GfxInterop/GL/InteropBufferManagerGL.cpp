#include "GfxInterop/GL/InteropBufferManagerGL.h"

#ifdef HAVE_CUDA
#include "GfxInterop/GL/CudaGLInteropMapper.h"
#endif  // HAVE_CUDA

#include "GfxInterop/UnstagedHostDeviceMapper.h"
#include "GfxInterop/UnsupportedMapperImpl.h"
#include "GfxInterop/Utils/BuildMappableBufferInternals.h"

namespace gfx {

InteropBufferManagerGL::InteropBufferManagerGL(DeviceContext& deviceCtx)
    : InteropBufferManager(deviceCtx) {
#ifndef OMNISCI_GL
  LOG(FATAL) << "OpenGL not supported";
#endif  // OMNISCI_GL
}

std::unique_ptr<InteropMapper>
gfx::InteropBufferManagerGL::createInteropMappableBufferImpl(
    std::string_view resource_tracking_string,
    const InteropBufferCreateInfo& create_info,
    const DeviceContext& device_ctx) {
  auto& resource_mgr = device_ctx.getResourceManager();

  switch (create_info.interop_type) {
    case InteropType::kHostDevice: {
      // NOTE: resource_mgr being passed as an argument twice looks odd, but the
      // second one is forwarded to the UnstagedHostDeviceMapper constructor. Not sure
      // there's a great way to avert that other than making a
      // build_mappable_buffer_internals specialization for UnstagedHostDeviceMapper
      return build_mappable_buffer_internals<UnstagedHostDeviceMapper>(
          resource_mgr, resource_tracking_string, create_info, resource_mgr);
    };
    case InteropType::kExternalProprietaryApi: {
      switch (device_ctx.getVendor()) {
        case DeviceVendor::kNvidia: {
#ifdef HAVE_CUDA
          return build_mappable_buffer_internals<CudaGLInteropMapper>(
              resource_mgr, resource_tracking_string, create_info);
#else
          // TODO(croot): should we just fallback to host-device interop?
          return build_mappable_buffer_internals<UnsupportedMapperImpl>(
              resource_mgr, resource_tracking_string, create_info);
#endif  // HAVE_CUDA
        };
        case DeviceVendor::kIntel:
        case DeviceVendor::kAMD:
        case DeviceVendor::kMesa:
        case DeviceVendor::kOther: {
          return build_mappable_buffer_internals<UnsupportedMapperImpl>(
              resource_mgr, resource_tracking_string, create_info);
        };
      }
    } break;
  };

  UNREACHABLE();
  return std::unique_ptr<InteropMapper>();
}

}  // namespace gfx
