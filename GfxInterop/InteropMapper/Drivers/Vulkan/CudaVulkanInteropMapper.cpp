#ifdef HAVE_CUDA
#ifdef HAVE_VULKAN

#include "GfxInterop/InteropMapper/Drivers/Vulkan/CudaVulkanInteropMapper.h"

#include "GfxDriver/Drivers/Vulkan/Resources/VulkanBaseBuffer.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"
#include "GfxInterop/InteropMapper/Utils/CudaContextUtils.h"
#include "GfxInterop/Utils/CudaErrorCheck.h"

namespace gfx {

namespace {

PFN_vkGetMemoryFdKHR get_vkGetMemoryFdKHR_function_ptr(
    const VulkanDeviceContext& device_ctx) {
  // NOTE: this is not multi-thread safe yet
  static std::map<VkDevice, PFN_vkGetMemoryFdKHR> fp_get_memory_fd_khr_map;
  auto vk_device_handle = device_ctx.getHandle();
  auto itr = fp_get_memory_fd_khr_map.find(vk_device_handle);
  if (itr == fp_get_memory_fd_khr_map.end()) {
    auto fp_get_memory_fd_khr =
        (PFN_vkGetMemoryFdKHR)vkGetDeviceProcAddr(vk_device_handle, "vkGetMemoryFdKHR");
    CHECK(fp_get_memory_fd_khr);
    bool inserted{false};
    std::tie(itr, inserted) =
        fp_get_memory_fd_khr_map.insert({vk_device_handle, fp_get_memory_fd_khr});
    CHECK(inserted);
  }
  return itr->second;
}

int get_memory_fd_handle(const VulkanDeviceContext& device_ctx, VkDeviceMemory memory) {
  // NOTE: this is the same as:
  // https://github.com/omnisci/omniscidb-internal/blob/v5.4.0/GfxDriver/Drivers/Vulkan/VulkanMemoryMgr.cpp#L24
  int fd = -1;

  VkMemoryGetFdInfoKHR vk_memory_get_fd_info_khr = {};
  vk_memory_get_fd_info_khr.sType = VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR;
  vk_memory_get_fd_info_khr.pNext = NULL;
  vk_memory_get_fd_info_khr.memory = memory;
  vk_memory_get_fd_info_khr.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;

  auto fp_get_memory_fd_khr = get_vkGetMemoryFdKHR_function_ptr(device_ctx);
  CHECK_VKRESULT(
      fp_get_memory_fd_khr(device_ctx.getHandle(), &vk_memory_get_fd_info_khr, &fd),
      "Failed to retrieve handle for memory");

  return fd;
}

}  // namespace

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

CudaVulkanInteropMapper::CudaVulkanInteropMapper(BufferWrapper& source_buffer)
    : InteropMapper(source_buffer)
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

    auto& vulkan_base_buffer =
        static_cast<VulkanBaseBuffer&>(getUnderlyingBuffer(source_buffer_));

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
    cuda_external_mem_handle_desc_.handle.fd =
        get_memory_fd_handle(static_cast<const VulkanDeviceContext&>(device_ctx),
                             getVkDeviceMemory(vulkan_base_buffer));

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

  // validate active context.
  // NOTE: it appears that an active context is no necessary for the below
  // cuDestroyExternalMemory or cuMemFree (in the mapped_device_ptr_ deleter), but it's
  // good practice to have the same context active for both map/unmap.
  CudaContextUtils::validateActiveCudaContext(getDeviceContext(), cuda_resource_ctx_);

  // unmap buffer object
  // NOTE: An "unmap" cuda method does not exist that pairs with
  // `cuExternalMemoryGetMappedBuffer`. It appears that just destroying the external
  // memory and releasing the device ptr are sufficient.
  CHECK(mapped_device_ptr_);
  CHECK(cuda_external_memory_);

  CHECK_RENDER_CUDA_ERRORS(cuDestroyExternalMemory(cuda_external_memory_), getDeviceId());
  cuda_external_memory_ = nullptr;
  cuda_resource_ctx_ = nullptr;
  mapped_device_ptr_ = nullptr;
}

}  // namespace gfx

#endif  // HAVE_VULKAN
#endif  // HAVE_CUDA
