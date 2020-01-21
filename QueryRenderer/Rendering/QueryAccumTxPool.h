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
  static const int32_t max_textures;

  QueryAccumTxPool(uint32_t start_tx_width,
                   uint32_t start_tx_height,
                   const GfxDriver::DeviceContext& device_context,
                   QueryRenderCompositor* compositor);
  ~QueryAccumTxPool();

  // Accumulation textures
  std::vector<GfxDriver::Texture2d*> acquireAccumTextures(uint32_t width,
                                                          uint32_t height,
                                                          int32_t num_textures);
  void releaseAccumTextures(const std::vector<GfxDriver::Texture2d*>& textures);

  // Extents textures
  GfxDriver::Texture2d* acquireExtentsTexture();
  void releaseExtentsTexture(GfxDriver::Texture2d* texture);

  // Texture sizing
  void resizeTextures(uint32_t width, uint32_t height);

 private:
  // Create a new accum texture and register it with the compositor
  void createAndRegisterAccumTexture(uint32_t width,
                                     uint32_t height,
                                     int32_t idx,
                                     int32_t num_textures);

  // Ensure we have the required textures for an acquireAccumTextures call
  void initializeAccumTextures(const int32_t num_textures);

  // Remove accum textures that have not been touched in a while
  void cleanupUnusedAccumTextures();

  struct TextureContainer {
    GfxDriver::resource_ptr<GfxDriver::Texture2d> texture;
    std::chrono::milliseconds last_used_time;
    // textures needs to stay aligned with the compositor's copies. This alignment is done
    // with this index, which is provided after the texture is registered with the
    // compositor
    int32_t accum_texture_index;

    TextureContainer(GfxDriver::resource_ptr<GfxDriver::Texture2d> texture, int32_t index)
        : texture(std::move(texture)), accum_texture_index(index) {
      last_used_time = getCurrentTimeMS();
    }
    void touch() { last_used_time = getCurrentTimeMS(); }
  };

  static bool containerCompare(const TextureContainer* a, const TextureContainer* b);

  using TextureContainerMap =
      std::unordered_map<GfxDriver::Texture2d*, std::unique_ptr<TextureContainer>>;

  uint32_t tx_width_;
  uint32_t tx_height_;

  const GfxDriver::DeviceContext& device_context_;
  GfxDriver::ResourceManager& resource_mgr_;
  QueryRenderCompositor* compositor_;
  TextureContainerMap accum_tx_map_;
  std::multiset<TextureContainer*,
                std::function<bool(const TextureContainer*, const TextureContainer*)>>
      free_accum_tx_queue_;

  TextureContainerMap extent_tx_map_;
  std::list<GfxDriver::Texture2d*> free_extents_tx_queue_;
  std::mutex pool_mutex_;
};

}  // namespace QueryRenderer
