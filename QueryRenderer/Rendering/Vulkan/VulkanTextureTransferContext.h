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
  explicit VulkanTextureTransferContext(const CudaMgr_Namespace::CudaMgr* cuda_mgr,
                                        const gfx::DeviceContext& device_ctx,
                                        std::string_view name);
  VulkanTextureTransferContext() = delete;

  ~VulkanTextureTransferContext();

  void setDestinationTextureArrays(
      std::vector<gfx::Texture2dArray*>&& texture_arrays) final;

  void registerSourceDevice(RootPerGpuData& gpu_data,
                            std::vector<gfx::Texture2d*>&& textures,
                            uint32_t dest_texture_array_index) final;

  void buildResources(uint32_t width, uint32_t height) final;
  void destroyResources();

  void copyTexturesFromDevice(GpuId source_gpu_id, SyncType sync_type) final;
  void copyTextureArrayFromDevice(GpuId source_gpu_id,
                                  const gfx::Texture2dArray* source_texture_array,
                                  uint32_t num_layers_to_copy) final;

  void waitComplete() final;

 private:
  class CudaStateGuard;
  const CudaMgr_Namespace::CudaMgr* cuda_mgr_;

  GpuId start_gpu_id_;

  const gfx::VulkanDeviceContext& dest_device_ctx_;
  const GpuId dest_gpu_id_;
  CUcontext dest_cuda_ctx_;

  uint32_t width_;
  uint32_t height_;
  size_t element_size_;  // size in bytes of texture element

  bool use_buffer_peer_copying_;

  // Texture arrays used in final RGBA/ID composite
  std::vector<gfx::Texture2dArray*> dest_texture_arrays_;
  std::vector<VkImage> dest_vk_image_arrays_;

  // Single layer textures for peer copying into the above arrays
  gfx::resource_ptr<gfx::Texture2d> peer_copy_dest_texture_;
  VkImage peer_copy_dest_vk_image_;

  // Destination buffer for peer copying on Kepler
  gfx::resource_ptr<gfx::Buffer> peer_copy_dest_buffer_;
  VkBuffer peer_copy_dest_vk_buffer_;

  // Imported memory resources for either buffer or texture depending on mode
  CudaImportedMemory peer_copy_cuda_resources_{};

  struct SourceGpuData {
    const gfx::VulkanDeviceContext& device_ctx;
    CUcontext cuda_ctx{nullptr};
    GpuId gpu_id{0};
    uint32_t dest_texture_array_index{0};
    std::vector<gfx::Texture2d*> textures;
    std::vector<VkImage> vk_images;
    std::vector<CudaImportedMemory> cuda_resources;

    // Src buffers to hold src images for peer copying on Kepler
    gfx::resource_ptr<gfx::Buffer> peer_copy_buffer;
    VkBuffer peer_copy_vk_buffer{VK_NULL_HANDLE};

    // Imported memory resources for either buffer or texture depending on mode
    CudaImportedMemory peer_copy_cuda_resources{};

    SourceGpuData() = delete;
    explicit SourceGpuData(const gfx::VulkanDeviceContext& device_ctx,
                           const CUcontext cuda_ctx,
                           GpuId gpu_id,
                           uint32_t dest_texture_array_index)
        : device_ctx{device_ctx}
        , cuda_ctx{cuda_ctx}
        , gpu_id{gpu_id}
        , dest_texture_array_index{dest_texture_array_index} {}
  };
  std::map<GpuId, SourceGpuData> source_gpu_data_;

  // Command pool for Vulkan commands (TODO: move to DeviceContext)
  std::unique_ptr<gfx::VulkanCommandPool> vk_cmd_pool_;

  // Cuda stream for issuing copies
  // TODO: This stream should probably be shared
  CUstream cuda_stream_;

  // Semaphores to allow synchronizing Cuda and Vulkan
  VkSemaphore vk_vulkan_done_semaphore_;  // Vulkan done
  CUexternalSemaphore cu_vulkan_done_semaphore_;
  VkSemaphore vk_cuda_done_semaphore_;  // Cuda done
  CUexternalSemaphore cu_cuda_done_semaphore_;

  void copyDstTextureToDstTextureArray(gfx::Texture2d& texture,
                                       gfx::Texture2dArray& texture_array,
                                       uint32_t layer);

  void copyLocalTexturesToTextureArrays(
      const std::vector<gfx::Texture2d*>& textures,
      const std::vector<gfx::Texture2dArray*>& texture_arrays,
      uint32_t array_layer);

  //
  // Buffer copy support (Kepler)
  //
  void copySrcImageToSrcBuffer(SourceGpuData& src_gpu_data,
                               VkImage src_image,
                               uint32_t layer_index,
                               VkImageLayout src_layout);

  void transitionSrcTexture(SourceGpuData& src_gpu_data,
                            const uint32_t texture_index,
                            gfx::ImageLayout layout);

  void copyDstBufferToDstTextureArray(gfx::Texture2dArray& texture_array,
                                      uint32_t dst_layer,
                                      VkImageLayout dst_layout);

  void copyTextureArrayFromDeviceViaBuffer(
      SourceGpuData& src_data,
      const gfx::Texture2dArray* source_texture_array,
      uint32_t num_layers_to_copy);
};

}  // namespace QueryRenderer
