#pragma once

#include <memory>
#include <vector>

#include "CudaMgr/CudaMgr.h"
#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Resources/Texture2d.h"
#include "QueryRenderer/PerGpuData.h"

namespace QueryRenderer {

/**
 * TextureTransferContext
 *
 * Copies 1 or more Texture2ds into one or more Texture2dArrays.
 * Also able to copy a single Texture2dArray into a destination TextureArray
 *
 * Implementations use Cuda to perform the peer-to-peer copying
 *
 * Cuda resources required for the copy are always cached for the destination
 * texture arrays. Source textures can be cached as well. There is also a
 * function for copying uncached source textures
 *
 * */

class TextureTransferContext {
 public:
  // TEMP enum to identify sync requirements for copyTexturesFromDevice
  // TODO: replace with semaphores OR standardize this and use it to
  // to replace the name in the factory
  enum class SyncType { kRGBA, kID };

  // Factory function
  // Returns proper implementation based on DriverType
  static std::unique_ptr<TextureTransferContext> create(
      const GlobalRenderContext& global_ctx,
      const CudaMgr_Namespace::CudaMgr* cuda_mgr,
      const gfx::DeviceContext& device_ctx,
      std::string_view name);

  explicit TextureTransferContext(const std::string_view name) : name_{name} {}
  virtual ~TextureTransferContext() = default;

  const std::string& getName() const;

  virtual void setDestinationTextureArrays(
      std::vector<gfx::Texture2dArray*>&& texture_arrays) = 0;

  virtual void registerSourceDevice(RootPerGpuData& gpu_data,
                                    std::vector<const gfx::Texture2d*>&& textures,
                                    uint32_t dest_texture_array_index) = 0;

  virtual void buildResources(uint32_t width, uint32_t height) = 0;

  // Copy all textures from a source GPU to the correct layer of the
  // destination texture array. Source textures must have been set using
  // registerSourceDevice() which caches the cuda resources required for copying
  // Used to copy standard RGBA and ID buffers
  virtual void copyTexturesFromDevice(GpuId source_gpu_id, SyncType sync_type) = 0;

  // Copy the source texture array from source GPU to the destination
  // texture array. Source GPU must have been set using registerSourceDevice,
  // but previously registered source textures are ignored. Instead cuda
  // resources are created and destroyed within this call. This is used to
  // composite accumulation textures
  virtual void copyTextureArrayFromDevice(GpuId source_gpu_id,
                                          const gfx::Texture2dArray* source_texture_array,
                                          uint32_t num_layers_to_copy) = 0;

  virtual void waitComplete(){};

 protected:
  std::string name_;
};

}  // namespace QueryRenderer
