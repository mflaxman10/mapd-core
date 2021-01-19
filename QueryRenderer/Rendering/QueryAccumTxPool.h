#pragma once

#include <list>
#include <mutex>
#include <set>
#include <unordered_map>

#include "GfxDriver/Resources/ResourcePtr.h"
#include "GfxDriver/Types.h"
#include "QueryRenderer/Rendering/Types.h"
#include "QueryRenderer/Utils/TimeUtils.h"

namespace QueryRenderer {

class QueryAccumTxPool {
 public:
  QueryAccumTxPool(uint32_t start_tx_width,
                   uint32_t start_tx_height,
                   const gfx::DeviceContext& device_context);
  ~QueryAccumTxPool();

  // Accumulation textures
  gfx::Texture2dArray* acquireAccumTextureArray(uint32_t width,
                                                uint32_t height,
                                                uint32_t depth);
  void releaseAccumTextureArray(gfx::Texture2dArray* texture_array);

  // Extents textures
  gfx::Texture2d* acquireExtentsTexture();
  void releaseExtentsTexture(gfx::Texture2d* texture);

  // Texture sizing
  void resizeTextures(uint32_t width, uint32_t height);

 private:
  const gfx::DeviceContext& device_context_;
  gfx::ResourceManager& resource_mgr_;
  std::mutex pool_mutex_;
  uint32_t tx_width_;
  uint32_t tx_height_;

  template <class T>
  struct ResourceContainer {
    gfx::resource_ptr<T> resource;
    std::chrono::milliseconds last_used_time;

    ResourceContainer(gfx::resource_ptr<T> resource) : resource{std::move(resource)} {
      last_used_time = getCurrentTimeMS();
    }

    void touch() { last_used_time = getCurrentTimeMS(); }
  };

  using TextureContainer = ResourceContainer<gfx::Texture2d>;
  using TextureContainerMap =
      std::unordered_map<gfx::Texture2d*, std::unique_ptr<TextureContainer>>;
  using TextureFreeList = std::list<gfx::Texture2d*>;
  using TextureArrayContainer = ResourceContainer<gfx::Texture2dArray>;
  using TextureArrayContainerMap =
      std::unordered_map<gfx::Texture2dArray*, std::unique_ptr<TextureArrayContainer>>;
  using TextureArrayFreeList = std::list<gfx::Texture2dArray*>;

  TextureArrayContainerMap accum_tx_map_;
  TextureArrayFreeList free_accum_tx_queue_;

  TextureContainerMap extent_tx_map_;
  TextureFreeList free_extents_tx_queue_;
};

}  // namespace QueryRenderer
