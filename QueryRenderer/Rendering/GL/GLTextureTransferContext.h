#pragma once

#include <map>
#include <vector>

#include "CudaMgr/CudaMgr.h"
#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Resources/Texture2d.h"
#include "GfxDriver/Resources/Texture2dArray.h"
#include "QueryRenderer/PerGpuData.h"
#include "QueryRenderer/Scales/Types.h"

namespace QueryRenderer {
/**
 * GLTextureTransferContext
 *
 * Copies 1 or more OpenGL based Texture2d into one or more Texture2dArrays.
 *
 * vector index controlling which Texture2dArray to copy to is controlled by
 * the Texture2d vector index
 * Texture2dArray's array index is set by the client when registering
 * a device. This enables tolerance of sparse gpu_ids in the used_gpu set, in
 * cases where a query doesn't use a contiguous group of gpus. See BE-5089
 *
 * Implementation uses Cuda to perform the peer-to-peer copying since OpenGL
 * does not support peer-to-peer copying.
 *
 * Cuda resources required for the copy are always cached for the destination
 * texture arrays. Source textures can be cached as well. There is also a
 * function for copying uncached source textures
 *
 * */
class GLTextureTransferContext {
 public:
  explicit GLTextureTransferContext(const CudaMgr_Namespace::CudaMgr* cuda_mgr,
                                    const gfx::DeviceContext& device_ctx);
  GLTextureTransferContext() = delete;

  ~GLTextureTransferContext();

  void setDestinationTextureArrays(std::vector<gfx::Texture2dArray*>&& texture_arrays);

  void registerSourceDevice(RootPerGpuData& gpu_data,
                            std::vector<gfx::Texture2d*>&& textures,
                            uint32_t dest_texture_array_index);

  void buildCudaResources(uint32_t width, uint32_t height);
  void destroyCudaResources();

  // Copy all textures from a source GPU to the correct layer of the
  // destination texture array. Source textures must have been set using
  // registerSourceDevice() which caches the cuda resources required for copying
  void copyTexturesFromDevice(GpuId source_gpu_id);

  // Copy the vector of source textures from source GPU to the destination
  // texture array. Source GPU must have been set using registerSourceDevice,
  // but previously registred source textures are ignored. Instead cuda
  // resources are created and destroyed within this call
  void copyTexturesFromDevice(GpuId source_gpu_id,
                              const std::vector<gfx::Texture2d*>& source_textures);

 private:
  class CudaStateGuard;
  const CudaMgr_Namespace::CudaMgr* cuda_mgr_;

  GpuId start_gpu_id_;

  const gfx::DeviceContext& dest_device_ctx_;
  const GpuId dest_gpu_id_;
  CUcontext dest_cuda_ctx_;

  uint32_t width_;
  uint32_t height_;
  size_t element_size_;  // size in bytes of texture element

  std::vector<gfx::Texture2dArray*> dest_texture_arrays_;
  std::vector<CUgraphicsResource> dest_cuda_resources_;

  struct SourceGpuData {
    const gfx::DeviceContext& device_ctx;
    CUcontext cuda_ctx{nullptr};
    GpuId gpu_id{0};
    uint32_t dest_texture_array_index{0};
    std::vector<gfx::Texture2d*> textures;
    std::vector<CUgraphicsResource> cuda_resources;

    SourceGpuData() = delete;
    explicit SourceGpuData(const gfx::DeviceContext& device_ctx,
                           const CUcontext cuda_ctx,
                           GpuId gpu_id,
                           uint32_t dest_texture_array_index)
        : device_ctx{device_ctx}
        , cuda_ctx{cuda_ctx}
        , gpu_id{gpu_id}
        , dest_texture_array_index{dest_texture_array_index} {}
  };
  std::map<GpuId, SourceGpuData> source_gpu_data_;
};

}  // namespace QueryRenderer
