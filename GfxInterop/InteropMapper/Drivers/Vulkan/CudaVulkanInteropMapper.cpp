#include "GfxInterop/InteropMapper/Drivers/Vulkan/CudaVulkanInteropMapper.h"

#include "GfxDriver/Drivers/Vulkan/Resources/VulkanBaseBuffer.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "GfxInterop/InteropMapper/Utils/CudaContextUtils.h"
#include "GfxInterop/Utils/CudaErrorCheck.h"

namespace gfx {

void CudaVulkanInteropMapper::MappedDevicePtrDeleter::operator()(
    CUdeviceptr* device_ptr) {
  if (device_ptr) {
    if (*device_ptr != 0) {
      CHECK(cuMemFree(*device_ptr) == CUDA_SUCCESS);
    }
    delete device_ptr;
  }
}

CudaVulkanInteropMapper::CudaDeviceUniquePtr
CudaVulkanInteropMapper::makeCudaDeviceUniquePtr() {
  return CudaDeviceUniquePtr(new CUdeviceptr(0));
}

CudaVulkanInteropMapper::CudaVulkanInteropMapper(
    resource_ptr<BufferWrapper>&& source_buffer)
    : InteropMapper(std::move(source_buffer))
    , cuda_resource_ctx_{nullptr}
    , cuda_external_memory_{nullptr}
    , cuda_external_mem_handle_desc_{}
    , cuda_external_mem_desc_{} {}

CudaVulkanInteropMapper::~CudaVulkanInteropMapper() {}

void CudaVulkanInteropMapper::importVulkanExternalMemory() {
  if (!cuda_external_memory_) {
    auto const& device_ctx = getDeviceContext();

    CHECK(cuda_resource_ctx_ == nullptr);
    auto active_cuda_context = CudaContextUtils::validateActiveCudaContext(device_ctx);
    CHECK(active_cuda_context != nullptr);

    auto& source_buffer = getSourceBuffer();
    auto& vulkan_base_buffer =
        static_cast<VulkanBaseBuffer&>(getUnderlyingBuffer(source_buffer));

    // TODO(croot): the VkExportMemoryAllocateInfo struct built by VulkanMemoryMgr.cpp
    // only initializes the handleTypes property to
    // VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT. Therefore it is ok to just explicitly
    // set the external mem type here to CU_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD since
    // the two types are compatible. However it will probably be worthwhile to
    // sync/validate the two handles in case we extend our support here in the future,
    // which means VulkanBaseBuffer would need to keep track of the various AllocateInfo
    // structs used and have accessors to them.
    cuda_external_mem_handle_desc_.type = CU_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD;
    cuda_external_mem_handle_desc_.size = vulkan_base_buffer.getNumBytes();

    auto& vulkan_allocation = getVulkanAllocation(vulkan_base_buffer);
    CHECK(vulkan_allocation->getAllocationType() ==
          VulkanAllocation::AllocationType::kExportable);
    cuda_external_mem_handle_desc_.handle.fd =
        static_cast<VulkanExportableAllocation*>(vulkan_allocation.get())->exportHandle();

    cuda_external_mem_desc_.offset = 0;
    cuda_external_mem_desc_.flags = 0;
    cuda_external_mem_desc_.size = cuda_external_mem_handle_desc_.size;

    CHECK_RENDER_CUDA_ERRORS(
        cuImportExternalMemory(&cuda_external_memory_, &cuda_external_mem_handle_desc_),
        getDeviceId());

    cuda_resource_ctx_ = active_cuda_context;
  } else {
    CHECK(cuda_resource_ctx_ != nullptr);
    CudaContextUtils::validateActiveCudaContext(getDeviceContext(), cuda_resource_ctx_);
  }
}

InteropMappedBufferDescriptor CudaVulkanInteropMapper::mapImpl() {
  // now map the buffer for cuda
  importVulkanExternalMemory();
  CHECK(cuda_external_memory_);

  if (!mapped_device_ptr_) {
    mapped_device_ptr_ = makeCudaDeviceUniquePtr();
  }

  CHECK_RENDER_CUDA_ERRORS(
      cuExternalMemoryGetMappedBuffer(
          mapped_device_ptr_.get(), cuda_external_memory_, &cuda_external_mem_desc_),
      getDeviceId());

  return {reinterpret_cast<decltype(InteropMappedBufferDescriptor::handle)>(
              *mapped_device_ptr_),
          cuda_external_mem_desc_.size};
}

void CudaVulkanInteropMapper::unmapImpl() noexcept {
  CHECK(cuda_resource_ctx_ != nullptr);

  CudaContextGuard cuda_context_guard(cuda_resource_ctx_, getDeviceContext());
  if (cuda_context_guard.isCudaValid()) {
    // unmap buffer object
    // NOTE: An "unmap" cuda method does not exist that pairs with
    // `cuExternalMemoryGetMappedBuffer`. It appears that just destroying the external
    // memory and releasing the device ptr are sufficient.
    CHECK(mapped_device_ptr_);
    CHECK(cuda_external_memory_);

    CHECK_RENDER_CUDA_ERRORS(cuDestroyExternalMemory(cuda_external_memory_),
                             getDeviceId());
  }
  cuda_external_memory_ = nullptr;
  cuda_resource_ctx_ = nullptr;
  mapped_device_ptr_ = nullptr;
}

}  // namespace gfx
