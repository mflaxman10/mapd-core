#pragma once

#include <map>
#include <vector>

#include <vulkan/vulkan.h>

#include "CudaMgr/CudaMgr.h"
#include "GfxDriver/Drivers/Vulkan/Commands/VulkanCommandBuffers.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Resources/Texture2d.h"
#include "GfxDriver/Resources/Texture2dArray.h"
#include "QueryRenderer/PerGpuData.h"
#include "QueryRenderer/Rendering/TextureTransferContext.h"
#include "QueryRenderer/Scales/Types.h"

namespace QueryRenderer {

struct CudaImportedMemory {
  CUexternalMemory ext_memory = nullptr;
  CUdeviceptr device_ptr = 0ULL;
  uint64_t memory_size = 0ULL;
};

/**
 * VulkanTextureTransferContext
 *
 * Copies 1 or more Vulkan based Texture2d into one or more Texture2dArrays
 *
 * */
class VulkanTextureTransferContext : public TextureTransferContext {
 public:
  explicit VulkanTextureTransferContext(const GlobalRenderContext& global_ctx,
                                        const CudaMgr_Namespace::CudaMgr* cuda_mgr,
                                        const gfx::DeviceContext& device_ctx,
                                        std::string_view name);
  VulkanTextureTransferContext() = delete;

  ~VulkanTextureTransferContext();

  void buildResources(uint32_t width, uint32_t height) final;
  void destroyResources();

  // singleton API
  void registerSourceDevice(const RootPerGpuData& gpu_data,
                            const std::vector<const gfx::Texture2d*>& src_id_textures,
                            uint32_t texture_array_index) final;

  void copyTexturesFromDevice(GpuId source_gpu_id,
                              SyncType sync_type,
                              const std::vector<gfx::resource_ptr<gfx::Texture2dArray>>&
                                  dst_texture_arrays) final;

  void copyTextureArrayFromDevice(GpuId source_gpu_id,
                                  const gfx::Texture2dArray& src_texture_array,
                                  const gfx::Texture2dArray& dst_texture_array,
                                  uint32_t num_layers_to_copy) final;

  void waitComplete() final;

 private:
  const GlobalRenderContext& global_ctx_;

  class CudaStateGuard;
  const CudaMgr_Namespace::CudaMgr* cuda_mgr_;

  GpuId start_gpu_id_;

  const gfx::VulkanDeviceContext& dest_device_ctx_;
  const GpuId dest_gpu_id_;
  CUcontext dest_cuda_ctx_;

  uint32_t width_;
  uint32_t height_;

  // Destination buffer for peer copying
  gfx::resource_ptr<gfx::Buffer> peer_copy_dest_buffer_;
  VkBuffer peer_copy_dest_vk_buffer_;

  // Imported cuda memory resources for the buffer
  CudaImportedMemory peer_copy_cuda_resources_;

  // Cuda events
  CUevent peer_copy_complete_event_;

  struct SourceGpuData {
    const gfx::VulkanDeviceContext& device_ctx;
    CUcontext cuda_ctx{nullptr};
    GpuId gpu_id{0};

    uint32_t dst_texture_array_index;

    // Src images
    VkImage rgba_vk_image{VK_NULL_HANDLE};
    std::vector<VkImage> id_vk_images;

    // Src buffer to hold src image data for peer copying
    gfx::resource_ptr<gfx::Buffer> peer_copy_buffer;
    VkBuffer peer_copy_vk_buffer{VK_NULL_HANDLE};

    // Imported memory resources for buffer
    CudaImportedMemory peer_copy_cuda_resources{};

    // Cuda stream on the source gpu to allow use of cuStreamWaitEvent
    CUstream cuda_stream{nullptr};

    // Vulkan semaphore to be signaled by stream when peer copy is complete
    VkSemaphore vk_peer_copy_done_semaphore{VK_NULL_HANDLE};
    CUexternalSemaphore cu_peer_copy_done_semaphore{nullptr};

    // Vulkan semaphores and Cuda event to be signaled when src image to buffer copy
    // complete

    // Signal image available for next RGBA sample extraction
    VkSemaphore vk_src_get_next_sample_semaphore{VK_NULL_HANDLE};
    // Signal image->buffer copy complete and begin peer-to-peer copy
    VkSemaphore vk_src_begin_peer_copy_semaphore{VK_NULL_HANDLE};
    CUexternalSemaphore cu_src_begin_peer_copy_semaphore{nullptr};
    // Event to signal so destination stream can proceed?
    CUevent src_begin_peer_copy_event{nullptr};

    SourceGpuData() = delete;
    explicit SourceGpuData(const gfx::VulkanDeviceContext& device_ctx,
                           const CUcontext cuda_ctx,
                           uint32_t dest_texture_array_index)
        : device_ctx{device_ctx}
        , cuda_ctx{cuda_ctx}
        , gpu_id{device_ctx.getGpuId()}
        , dst_texture_array_index{dest_texture_array_index} {}
  };
  std::map<GpuId, SourceGpuData> source_gpu_data_;

  // Command pool for Vulkan commands
  gfx::VulkanCommandPool& vk_cmd_pool_;

  // Cuda stream for issuing copies
  CUstream dest_cuda_stream_;

  // Semaphores to allow synchronizing Cuda and Vulkan
  VkSemaphore vk_vulkan_done_semaphore_;  // Vulkan done
  CUexternalSemaphore cu_vulkan_done_semaphore_;
  VkSemaphore vk_cuda_done_semaphore_;  // Cuda done
  CUexternalSemaphore cu_cuda_done_semaphore_;

  void copyLocalTexturesToTextureArrays(SyncType sync_type,
                                        const SourceGpuData& src_gpu_data,
                                        const std::vector<VkImage>& dst_images,
                                        uint32_t array_layer);

  //
  // Buffer copy support
  //
  void copySrcImageToSrcBuffer(SourceGpuData& src_gpu_data,
                               VkImage src_image,
                               uint32_t layer_index,
                               VkImageLayout src_layout,
                               std::optional<VkSemaphore> wait_semaphore,
                               const std::vector<VkSemaphore>& signal_semaphores);

  void transitionSrcTextures(SourceGpuData& src_gpu_data,
                             const std::vector<VkImage>& src_images,
                             gfx::ImageLayout layout);

  void copyDstBufferToDstImage(VkImage image,
                               uint32_t dst_layer,
                               VkImageLayout dst_layout);
};

}  // namespace QueryRenderer
