#pragma once

#include <cuda.h>

#include "QueryRenderer/Rendering/Types.h"
#include "QueryRenderer/Rendering/Vulkan/VulkanTextureTransferContext.h"

namespace QueryRenderer {

// State guard to automatially push/pop cuda contexts
class VulkanTextureTransferContext::CudaStateGuard {
 public:
  explicit CudaStateGuard(const CUcontext& cuda_ctx, const GpuId gpu_id);
  ~CudaStateGuard();

 private:
  GpuId gpu_id_;
};

// Utilities to import Vulkan image memory into cuda and retrieve the Cuda deviceptr
void init_cuda_vulkan_image(const GpuId gpu_id,
                            const gfx::Texture2d& texture,
                            CudaImportedMemory& cuda_imported_memory);

void init_cuda_vulkan_image(const GpuId gpu_id,
                            const gfx::Texture2dArray& texture_array,
                            CudaImportedMemory& cuda_imported_memory);

// Utility to import Vulkan buffer memory into cuda and retrieve the deviceptr
void init_cuda_vulkan_buffer(const GpuId gpu_id,
                             const gfx::Buffer& buffer,
                             CudaImportedMemory& cuda_imported_memory);

// Destroy imported memory resources (either image or buffer)
void destroy_cuda_imported_memory(CudaImportedMemory& cuda_imported_memory,
                                  const GpuId gpu_id);

// Utility to create and then import a Vulkan semaphore object into Cuda
// Used for synchronizing the two APIs. Currently supports binary semaphores only (no
// timeline semaphores)
void init_cuda_vulkan_semaphore(const gfx::VulkanDeviceContext& device_ctx,
                                VkSemaphore& vk_semaphore,
                                CUexternalSemaphore& cu_semaphore,
                                const std::string& vk_semaphore_name);

void destroy_cuda_vulkan_semaphore(const gfx::VulkanDeviceContext& device_ctx,
                                   VkSemaphore vk_semaphore,
                                   CUexternalSemaphore cu_semaphore);

}  // namespace QueryRenderer
