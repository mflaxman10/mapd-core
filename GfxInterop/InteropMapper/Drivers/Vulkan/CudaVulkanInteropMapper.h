#pragma once

#ifdef HAVE_CUDA
#ifdef HAVE_VULKAN

#include <cuda.h>

#include "GfxDriver/Drivers/Vulkan/Resources/VulkanBaseBufferInternalsAccessor.h"
#include "GfxInterop/InteropMapper/InteropMapper.h"

namespace gfx {

class CudaVulkanInteropMapper : public InteropMapper,
                                public VulkanBaseBufferInternalsAccessor {
 public:
  explicit CudaVulkanInteropMapper(BufferWrapper& source_buffer);
  CudaVulkanInteropMapper() = delete;
  ~CudaVulkanInteropMapper() override;

  static constexpr BufferAccessFlags generateSourceBufferAccessFlags() {
    return {BufferAccessType::kExternalApi, BufferAccessFreq::kDynamic};
  }

 private:
  CUcontext cuda_resource_ctx_;
  CUexternalMemory cuda_external_memory_;
  CUDA_EXTERNAL_MEMORY_HANDLE_DESC cuda_external_mem_handle_desc_;
  CUDA_EXTERNAL_MEMORY_BUFFER_DESC cuda_external_mem_desc_;

  struct MappedDevicePtrDeleter {
    void operator()(CUdeviceptr* device_ptr);
  };

  using CudaDeviceUniquePtr = std::unique_ptr<CUdeviceptr, MappedDevicePtrDeleter>;
  CudaDeviceUniquePtr mapped_device_ptr_;
  static CudaDeviceUniquePtr makeCudaDeviceUniquePtr();

  void importVulkanExternalMemory();

  InteropMappedBufferDescriptor mapImpl() override;
  void unmapImpl() noexcept override;
};

}  // namespace gfx

#endif  // HAVE_VULKAN
#endif  // HAVE_CUDA
