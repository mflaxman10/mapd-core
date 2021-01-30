#include "QueryRenderer/Rendering/QueryAccumTxPool.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/RenderError.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/Resources/Texture2d.h"
#include "GfxDriver/Resources/Texture2dArray.h"
#include "QueryRenderer/ResourceTracking.h"

#define TXPOOL_DEBUG_LOGGING 0

#if TXPOOL_DEBUG_LOGGING
#include <iostream>
#endif  // TXPOOL_DEBUG_LOGGING

namespace QueryRenderer {

using ::gfx::ImageUsageBits;
using ::gfx::PixelFormat;
using ::gfx::SamplerFilterMode;
using ::gfx::SamplerWrapMode;
using ::gfx::Texture2d;
using ::gfx::TextureSamplerState;

static constexpr uint32_t kMaxTextures = 500;

QueryAccumTxPool::QueryAccumTxPool(uint32_t start_tx_width,
                                   uint32_t start_tx_height,
                                   const gfx::DeviceContext& device_context)
    : device_context_(device_context)
    , resource_mgr_(device_context.getResourceManager())
    , tx_width_(start_tx_width)
    , tx_height_(start_tx_height) {}

QueryAccumTxPool::~QueryAccumTxPool() {
#if TXPOOL_DEBUG_LOGGING
  std::cout << "Destroy Pool" << std::endl;
#endif  // TXPOOL_DEBUG_LOGGING
  gfx::DeviceContext::ContextGuard ctx_guard(&device_context_, false);
  for (auto& map_item : accum_tx_map_) {
    resource_mgr_.destroyTexture2dArray(std::move(map_item.second->resource));
  }
  for (auto& map_item : extent_tx_map_) {
    resource_mgr_.destroyTexture2d(std::move(map_item.second->resource));
  }
}

gfx::Texture2dArray* QueryAccumTxPool::acquireAccumTextureArray(uint32_t width,
                                                                uint32_t height,
                                                                uint32_t depth) {
  std::lock_guard<std::mutex> pool_lock(pool_mutex_);

  CHECK_LE(width, tx_width_);
  CHECK_LE(height, tx_height_);

  gfx::Texture2dArray* raw_texture_array{};

  // try to find a suitable one in the free list
  for (auto itr = free_accum_tx_queue_.begin(); itr != free_accum_tx_queue_.end();
       itr++) {
    raw_texture_array = *itr;
    CHECK(raw_texture_array);
    if (raw_texture_array->getWidth() >= width &&
        raw_texture_array->getHeight() >= height &&
        raw_texture_array->getDepth() >= depth) {
      free_accum_tx_queue_.erase(itr);
      raw_texture_array->clearPixels();
#if TXPOOL_DEBUG_LOGGING
      std::cout << "Pool (" << device_context_.getGpuId() << ") Acquire array: ["
                << raw_texture_array << "] " << width << " x " << height << " x " << depth
                << "  REUSE" << std::endl;
#endif  // TXPOOL_DEBUG_LOGGING
      return raw_texture_array;
    } else {
      raw_texture_array->resize(width, height, depth);
#if TXPOOL_DEBUG_LOGGING
      std::cout << "Pool (" << device_context_.getGpuId() << ") Acquire array: ["
                << raw_texture_array << "] " << width << " x " << height << " x " << depth
                << "  REUSE [resized]" << std::endl;
#endif  // TXPOOL_DEBUG_LOGGING
      return raw_texture_array;
    }
  }

  // if that failed, create a new one (as render size)
  auto texture_array = resource_mgr_.createTexture2dArray(
      ResourceTrackingString("QueryAccumTxPool Texture"),
      tx_width_,
      tx_height_,
      depth,
      PixelFormat::kR32UI,
      1,
      ImageUsageBits::kStorageBit | ImageUsageBits::kSampledBit,
      TextureSamplerState(SamplerFilterMode::kNearest,
                          SamplerFilterMode::kNearest,
                          SamplerWrapMode::kClampEdge,
                          SamplerWrapMode::kClampEdge));
  raw_texture_array = texture_array.get();
  auto container = std::make_unique<TextureArrayContainer>(std::move(texture_array));
  CHECK(container);
  CHECK(accum_tx_map_.try_emplace(raw_texture_array, std::move(container)).second);
  raw_texture_array->clearPixels();
#if TXPOOL_DEBUG_LOGGING
  std::cout << "Pool (" << device_context_.getGpuId() << ") Acquire array: ["
            << raw_texture_array << "] " << width << " x " << height << " x " << depth
            << "  ALLOCATE" << std::endl;
#endif  // TXPOOL_DEBUG_LOGGING
  return raw_texture_array;
}

void QueryAccumTxPool::releaseAccumTextureArray(gfx::Texture2dArray* texture_array) {
  std::lock_guard<std::mutex> pool_lock(pool_mutex_);

#if TXPOOL_DEBUG_LOGGING
  std::cout << "Pool (" << device_context_.getGpuId() << ") Release array: ["
            << texture_array << "]" << std::endl;
#endif  // TXPOOL_DEBUG_LOGGING
  auto map_itr = accum_tx_map_.find(texture_array);
  CHECK(map_itr != accum_tx_map_.end());

  // Touch the texture and push to the back of the free list
  map_itr->second->touch();
  free_accum_tx_queue_.push_back(texture_array);

  // delete extents textures that have been unused for a while
  static const std::chrono::milliseconds max_idle_time =
      std::chrono::milliseconds(300000);  // 5 minutes
  std::chrono::milliseconds cutoff_time = getCurrentTimeMS() - max_idle_time;

  // Traverse the free list, popping textures off the front and destroying them
  // until we find the first non-expired texture
  while (free_accum_tx_queue_.begin() != free_accum_tx_queue_.end()) {
    map_itr = accum_tx_map_.find(free_accum_tx_queue_.front());
    CHECK(map_itr != accum_tx_map_.end());

    if (map_itr->second->last_used_time >= cutoff_time) {
      break;
    }

#if TXPOOL_DEBUG_LOGGING
    std::cout << "  Pool destroy expired array" << std::endl;
#endif  // TXPOOL_DEBUG_LOGGING
    resource_mgr_.destroyTexture2dArray(std::move(map_itr->second->resource));

    accum_tx_map_.erase(map_itr);
    free_accum_tx_queue_.pop_front();
  }
}

Texture2d* QueryAccumTxPool::acquireExtentsTexture() {
  std::lock_guard<std::mutex> pool_lock(pool_mutex_);

  gfx::Texture2d* raw_texture_pointer{};

  if (free_extents_tx_queue_.size() == 0) {
    auto texture = resource_mgr_.createTexture2d(
        ResourceTrackingString("QueryAccumTxPool Extents"),
        5,
        1,
        PixelFormat::kR32UI,
        1,
        ImageUsageBits::kStorageBit | ImageUsageBits::kSampledBit,
        TextureSamplerState(SamplerFilterMode::kNearest,
                            SamplerFilterMode::kNearest,
                            SamplerWrapMode::kClampEdge,
                            SamplerWrapMode::kClampEdge));
    raw_texture_pointer = texture.get();
    auto container = std::make_unique<TextureContainer>(std::move(texture));
    CHECK(container);
    CHECK(extent_tx_map_.try_emplace(raw_texture_pointer, std::move(container)).second);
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
  static const std::chrono::milliseconds max_idle_time =
      std::chrono::milliseconds(300000);  // 5 minutes
  std::chrono::milliseconds cutoff_time = getCurrentTimeMS() - max_idle_time;

  // Traverse the free list, popping textures off the front and destroying them
  // until we find the first non-expired texture
  while (free_extents_tx_queue_.begin() != free_extents_tx_queue_.end()) {
    map_itr = extent_tx_map_.find(free_extents_tx_queue_.front());
    CHECK(map_itr != extent_tx_map_.end());

    if (map_itr->second->last_used_time >= cutoff_time) {
      break;
    }

    resource_mgr_.destroyTexture2d(std::move(map_itr->second->resource));

    extent_tx_map_.erase(map_itr);
    free_extents_tx_queue_.pop_front();
  }
}

void QueryAccumTxPool::resizeTextures(uint32_t width, uint32_t height) {
  std::lock_guard<std::mutex> pool_lock(pool_mutex_);
  gfx::DeviceContext::ContextGuard ctx_guard(&device_context_, true);

  for (auto& item : accum_tx_map_) {
    item.first->resize(width, height);
  }
  tx_width_ = width;
  tx_height_ = height;
}

}  // namespace QueryRenderer
