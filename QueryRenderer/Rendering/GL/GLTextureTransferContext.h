#pragma once

#include <map>
#include <vector>

#include <glbinding/gl/enum.h>
#include <glbinding/gl/functions.h>
#include <glbinding/gl/types.h>

#include "CudaMgr/CudaMgr.h"
#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Resources/Texture.h"
#include "QueryRenderer/PerGpuData.h"
#include "QueryRenderer/Rendering/TextureTransferContext.h"
#include "QueryRenderer/Scales/Types.h"

namespace QueryRenderer {

/**
 * GLTextureTransferContext
 *
 * Copies 1 or more OpenGL based GLTexture2d into one or more GLTexture2dArrays
 *
 * */
class GLTextureTransferContext : public TextureTransferContext {
 public:
  explicit GLTextureTransferContext(const GlobalRenderContext& global_ctx,
                                    const CudaMgr_Namespace::CudaMgr* cuda_mgr,
                                    const gfx::DeviceContext& device_ctx,
                                    std::string_view name);
  GLTextureTransferContext() = delete;

  ~GLTextureTransferContext() override;

  void setDestinationTextureArrays(std::vector<gfx::Texture*>&& texture_arrays) final;

  void registerSourceDevice(const RootPerGpuData& gpu_data,
                            std::vector<const gfx::Texture*>&& textures,
                            uint32_t dest_texture_array_index) final;

  void buildResources(uint32_t width, uint32_t height) final;
  void destroyResources();

  void updateTileQueue(uint32_t width, uint32_t height) final {}

  void copyTexturesFromDevice(GpuId source_gpu_id, SyncType sync_type) final;
  void copyTextureArrayFromDevice(GpuId source_gpu_id,
                                  const gfx::Texture* source_texture_array,
                                  uint32_t num_layers_to_copy,
                                  ArrayLayerTransferredCBFunc layer_transfer_cb) final;

 private:
  const GlobalRenderContext& global_ctx_;

  class CudaGLStateGuard;
  const CudaMgr_Namespace::CudaMgr* cuda_mgr_;

  GpuId start_gpu_id_;

  const gfx::DeviceContext& dest_device_ctx_;
  const GpuId dest_gpu_id_;
  CUcontext dest_cuda_ctx_;

  uint32_t width_;
  uint32_t height_;
  size_t element_size_;  // size in bytes of texture element

  std::vector<gfx::Texture*> dest_texture_arrays_;
  std::vector<CUgraphicsResource> dest_cuda_resources_;

  struct SourceGpuData {
    const gfx::DeviceContext& device_ctx;
    CUcontext cuda_ctx{nullptr};
    GpuId gpu_id{0};
    uint32_t dest_texture_array_index{0};
    std::vector<const gfx::Texture*> textures;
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
