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
                            CudaImportedImage& cuda_imported_image);

void init_cuda_vulkan_image(const GpuId gpu_id,
                            const gfx::Texture2dArray& texture_array,
                            CudaImportedImage& cuda_imported_image);

void destroy_cuda_vulkan_image(CudaImportedImage& cuda_imported_image,
                               const GpuId gpu_id);

// Utility to create and then import a Vulkan semaphore object into Cuda
// Used for synchronizing the two APIs. Currently supports binary semaphores only (no
// timeline semaphores)
void init_cuda_vulkan_semaphore(const gfx::VulkanDeviceContext& device_ctx,
                                VkSemaphore& vk_semaphore,
                                CUexternalSemaphore& cu_semaphore);

void destroy_cuda_vulkan_semaphore(const gfx::VulkanDeviceContext& device_ctx,
                                   VkSemaphore vk_semaphore,
                                   CUexternalSemaphore cu_semaphore);

}  // namespace QueryRenderer
