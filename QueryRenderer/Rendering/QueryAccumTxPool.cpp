#include "QueryRenderer/Rendering/QueryAccumTxPool.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/Resources/Texture2d.h"
#include "QueryRenderer/Rendering/QueryRenderCompositor.h"
#include "QueryRenderer/ResourceTracking.h"

namespace QueryRenderer {

using ::GfxDriver::PixelFormat;
using ::GfxDriver::SamplerFilterMode;
using ::GfxDriver::SamplerWrapMode;
using ::GfxDriver::Texture2d;
using ::GfxDriver::TextureSamplerState;

bool QueryAccumTxPool::containerCompare(const TextureContainer* a,
                                        const TextureContainer* b) {
  return a->accum_texture_index < b->accum_texture_index;
}

const int32_t QueryAccumTxPool::max_textures = 500;

QueryAccumTxPool::QueryAccumTxPool(uint32_t start_tx_width,
                                   uint32_t start_tx_height,
                                   const GfxDriver::DeviceContext& device_context,
                                   QueryRenderCompositor* compositor)
    : tx_width_(start_tx_width)
    , tx_height_(start_tx_height)
    , device_context_(device_context)
    , resource_mgr_(device_context.getResourceManager())
    , compositor_(compositor)
    , free_accum_tx_queue_(&QueryAccumTxPool::containerCompare) {}

QueryAccumTxPool::~QueryAccumTxPool() {
  if (accum_tx_map_.size()) {
    if (compositor_) {
      compositor_->unregisterAllAccumulatorTextures();
    }
  }
  GfxDriver::DeviceContext::ContextGuard ctx_guard(&device_context_, false);
  for (auto& map_item : accum_tx_map_) {
    resource_mgr_.destroyTexture2d(std::move(map_item.second->texture));
  }
  for (auto& map_item : extent_tx_map_) {
    resource_mgr_.destroyTexture2d(std::move(map_item.second->texture));
  }
}

void QueryAccumTxPool::createAndRegisterAccumTexture(uint32_t width,
                                                     uint32_t height,
                                                     int32_t idx,
                                                     int32_t num_textures) {
  RUNTIME_EX_ASSERT(accum_tx_map_.size() < max_textures,
                    "Max number of accumulation textures in pool reached!");
  auto texture =
      resource_mgr_.createTexture2d(ResourceTrackingString("QueryAccumTxPool Texture"),
                                    width,
                                    height,
                                    PixelFormat::kR32UI,
                                    1,
                                    TextureSamplerState(SamplerFilterMode::kNearest,
                                                        SamplerFilterMode::kNearest,
                                                        SamplerWrapMode::kClampEdge,
                                                        SamplerWrapMode::kClampEdge));
  auto* raw_texture_pointer = texture.get();
  auto tx_container = std::make_unique<TextureContainer>(std::move(texture), idx);
  CHECK(tx_container);
  auto [map_itr, did_insert] =
      accum_tx_map_.try_emplace(raw_texture_pointer, std::move(tx_container));
  CHECK(did_insert);
  free_accum_tx_queue_.insert(map_itr->second.get());

  if (compositor_) {
    compositor_->registerAccumulatorTexture(raw_texture_pointer, idx, num_textures);
  }
}

void QueryAccumTxPool::initializeAccumTextures(const int32_t num_textures) {
  // NOTE: call of this function must lock the pool_mutex_
  auto free_itr = free_accum_tx_queue_.begin();
  for (int32_t i = 0; i < num_textures; ++i) {
    while (free_itr != free_accum_tx_queue_.end() &&
           (*free_itr)->accum_texture_index < i) {
      free_itr++;
    }

    if (free_itr == free_accum_tx_queue_.end()) {
      for (int32_t j = i; j < num_textures; ++j) {
        createAndRegisterAccumTexture(tx_width_, tx_height_, j, num_textures);
      }
      break;
    } else if ((*free_itr)->accum_texture_index > i) {
      createAndRegisterAccumTexture(tx_width_, tx_height_, i, num_textures);
    } else {
      free_itr++;
    }
  }
}

void QueryAccumTxPool::cleanupUnusedAccumTextures() {
  // NOTE: caller of this function must lock pool_mutex_

  // delete accumTxs that have been inactive for a while
  static const std::chrono::milliseconds maxAccumTxIdleTime =
      std::chrono::milliseconds(300000);  // 5 minutes
  std::chrono::milliseconds cutoffTime = getCurrentTimeMS() - maxAccumTxIdleTime;

  auto free_itr = free_accum_tx_queue_.begin();
  decltype(free_itr) nextitr;
  while (free_itr != free_accum_tx_queue_.end()) {
    if ((*free_itr)->last_used_time < cutoffTime) {
      auto map_itr = accum_tx_map_.find((*free_itr)->texture.get());
      CHECK(map_itr != accum_tx_map_.end());
      auto* free_tex_container = *free_itr;
      CHECK(free_tex_container);
      if (compositor_) {
        compositor_->unregisterAccumulatorTexture(
            free_tex_container->texture.get(), free_tex_container->accum_texture_index);
      }
      resource_mgr_.destroyTexture2d(std::move(free_tex_container->texture));

      CHECK(map_itr != accum_tx_map_.end());
      accum_tx_map_.erase(map_itr);

      nextitr = free_itr;
      nextitr++;
      free_accum_tx_queue_.erase(free_itr);
      free_itr = nextitr;
    } else {
      free_itr++;
    }
  }
}

std::vector<Texture2d*> QueryAccumTxPool::acquireAccumTextures(uint32_t width,
                                                               uint32_t height,
                                                               int32_t num_textures) {
  std::lock_guard<std::mutex> pool_lock(pool_mutex_);

  CHECK_LE(width, tx_width_);
  CHECK_LE(height, tx_height_);

  std::vector<Texture2d*> textures(num_textures);

  initializeAccumTextures(num_textures);

  auto free_itr = free_accum_tx_queue_.begin();

  for (int32_t i = 0; i < num_textures; ++i) {
    while (free_itr != free_accum_tx_queue_.end() &&
           (*free_itr)->accum_texture_index < i) {
      free_itr++;
    }
    CHECK(free_itr != free_accum_tx_queue_.end() &&
          (*free_itr)->accum_texture_index == i);

    auto* texture = (*free_itr)->texture.get();

    auto next_free_itr = free_itr;
    next_free_itr++;
    free_accum_tx_queue_.erase(free_itr);
    free_itr = next_free_itr;

    // What if the consumer of the texture resizes it outside of here?
    // Should we check that here? Currently that isn't done, but what if
    // the consumer does that?
    CHECK_EQ(texture->getWidth(), tx_width_);
    CHECK_EQ(texture->getHeight(), tx_height_);

    // TODO(croot): clear the texture before returning
    texture->clearRegion(0, 0, width, height, PixelFormat::kR32UI);

    textures[i] = texture;
  }

  return textures;
}

void QueryAccumTxPool::releaseAccumTextures(const std::vector<Texture2d*>& textures) {
  std::lock_guard<std::mutex> pool_lock(pool_mutex_);

  cleanupUnusedAccumTextures();

  for (auto& accum_texture : textures) {
    auto map_itr = accum_tx_map_.find(accum_texture);
    CHECK(map_itr != accum_tx_map_.end());
    auto* tx_container = map_itr->second.get();
    tx_container->touch();
    free_accum_tx_queue_.insert(tx_container);
  }
}

Texture2d* QueryAccumTxPool::acquireExtentsTexture() {
  // NOTE: the pool mutex must be locked before calling this function
  GfxDriver::Texture2d* raw_texture_pointer{};

  if (free_extents_tx_queue_.size() == 0) {
    auto texture =
        resource_mgr_.createTexture2d(ResourceTrackingString("QueryAccumTxPool Extents"),
                                      5,
                                      1,
                                      PixelFormat::kR32UI,
                                      1,
                                      TextureSamplerState(SamplerFilterMode::kNearest,
                                                          SamplerFilterMode::kNearest,
                                                          SamplerWrapMode::kClampEdge,
                                                          SamplerWrapMode::kClampEdge));
    raw_texture_pointer = texture.get();
    auto tx_container = std::make_unique<TextureContainer>(std::move(texture), -1);
    CHECK(tx_container);
    CHECK(
        extent_tx_map_.try_emplace(raw_texture_pointer, std::move(tx_container)).second);
  } else {
    raw_texture_pointer = free_extents_tx_queue_.front();
    free_extents_tx_queue_.pop_front();
  }

  return raw_texture_pointer;
}

void QueryAccumTxPool::releaseExtentsTexture(Texture2d* texture) {
  std::lock_guard<std::mutex> pool_lock(pool_mutex_);

  auto map_itr = extent_tx_map_.find(texture);
  CHECK(map_itr != extent_tx_map_.end());

  // Touch the texture and push to the back of the free list
  map_itr->second->touch();
  free_extents_tx_queue_.push_back(texture);

  // delete extents textures that have been unused for a while
  static const std::chrono::milliseconds maxIdleTime =
      std::chrono::milliseconds(300000);  // 5 minutes
  std::chrono::milliseconds cutoffTime = getCurrentTimeMS() - maxIdleTime;

  // Traverse the free list, popping textures off the front and destroying them
  // until we find the first non-expired texture
  while (free_extents_tx_queue_.begin() != free_extents_tx_queue_.end()) {
    map_itr = extent_tx_map_.find(free_extents_tx_queue_.front());
    CHECK(map_itr != extent_tx_map_.end());

    if (map_itr->second->last_used_time >= cutoffTime) {
      break;
    }

    resource_mgr_.destroyTexture2d(std::move(map_itr->second->texture));

    extent_tx_map_.erase(map_itr);
    free_extents_tx_queue_.pop_front();
  }
}

void QueryAccumTxPool::resizeTextures(uint32_t width, uint32_t height) {
  uint32_t my_width, my_height;

  std::lock_guard<std::mutex> pool_lock(pool_mutex_);
  GfxDriver::DeviceContext::ContextGuard ctx_guard(&device_context_, true);

  for (auto& item : accum_tx_map_) {
    auto* tex = item.first;
    my_width = std::max(width, tex->getWidth());
    my_height = std::max(height, tex->getHeight());

    tex->resize(my_width, my_height);
  }
  tx_width_ = width;
  tx_height_ = height;
}

}  // namespace QueryRenderer
