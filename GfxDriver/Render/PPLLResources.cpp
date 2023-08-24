#include "GfxDriver/Render/PPLLResources.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Objects/TileBuilder.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Render/PPLLConstants.h"
#include "GfxDriver/Render/shaders/PPLL/ppllCommon.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/Resources/Texture.h"

namespace gfx {

//
// PPLLResources class
//
PPLLResources::PPLLResources(const DeviceContext& device,
                             PipelineResources&& stats_pipeline_resources,
                             PipelineResources&& tile_stats_pipeline_resources,
                             PipelineResources&& debug_vis_pipeline_resources)
    : device_{device}
    , num_pixels_in_largest_tile_{0u}
    , counts_view_id_{0u}
    , external_counts_texture_{nullptr}
    , counts_image_handle_{0u}
    , counts_image_view_handle_{0u} {
  pipeline_resources_[kStats] = std::move(stats_pipeline_resources);
  pipeline_resources_[kTileStats] = std::move(tile_stats_pipeline_resources);
  pipeline_resources_[kDebugVis] = std::move(debug_vis_pipeline_resources);
  auto gpu_id = device_.getGpuId();
  for (auto const& resource : pipeline_resources_) {
    CHECK(resource.material);
    CHECK(resource.pipeline);
    CHECK_EQ(resource.material->getDeviceContext().getGpuId(), gpu_id);
    CHECK_EQ(resource.pipeline->getDeviceContext().getGpuId(), gpu_id);
  }

  auto& resource_mgr = device.getResourceManager();

  // create image data uniform buffer
  image_info_buffer_ = resource_mgr.createBuffer(
      "PPLL Image Data UBO",
      {BufferType::kUnspecified, sizeof(ImageInfo), BufferUsageBits::kUniformBufferBit});

  // create tiles uniform buffer
  tile_info_buffer_ =
      resource_mgr.createBuffer("PPLL Tiles UBO",
                                {gfx::BufferType::kUnspecified,
                                 sizeof(gfx::Rect2D) * kNumPPLLSharedUboTiles,
                                 BufferUsageBits::kUniformBufferBit});

  // create stats buffer
  stats_buffer_ = resource_mgr.createBuffer("PPLL Fragment Stats",
                                            {gfx::BufferType::kUnspecified,
                                             sizeof(PPLLFragmentStats) * kNumPPLLTiles,
                                             BufferUsageBits::kStorageBufferBit});

  // create fragment alloc atomic buffer
  alloc_buffer_ = resource_mgr.createBuffer("PPLL Alloc",
                                            {gfx::BufferType::kUnspecified,
                                             sizeof(uint32_t),
                                             BufferUsageBits::kStorageBufferBit});

  // Set static resource descriptors
  auto const& stats_buffer = getStatsBuffer();
  auto const& image_info_buffer = getImageInfoBuffer();
  auto* material = getPipelineMaterial(PPLLResources::PipelineType::kStats);
  material->bindShaderStorageBufferToBlock("PPLL_STAT_COUNTERS_SSBO", stats_buffer);
  material->bindExternalUniformBufferToBlock("IMAGE_INFO_UBO", image_info_buffer);

  material = getPipelineMaterial(PPLLResources::PipelineType::kTileStats);
  material->bindShaderStorageBufferToBlock("PPLL_STAT_COUNTERS_SSBO", stats_buffer);
  material->bindExternalUniformBufferToBlock("IMAGE_TILES_UBO", getTileInfoBuffer());

  material = getPipelineMaterial(PPLLResources::PipelineType::kDebugVis);
  material->bindShaderStorageBufferToBlock("PPLL_STAT_COUNTERS_SSBO", stats_buffer);
  material->bindExternalUniformBufferToBlock("IMAGE_INFO_UBO", image_info_buffer);
}

PPLLResources::~PPLLResources() {
  destroyResources();
}

void PPLLResources::destroyResources() {
  RENDER_LOG_SCOPE();
  auto& resource_mgr = device_.getResourceManager();

  if (image_info_buffer_) {
    resource_mgr.destroyBuffer(std::move(image_info_buffer_));
  }
  if (tile_info_buffer_) {
    resource_mgr.destroyBuffer(std::move(tile_info_buffer_));
  }
  if (stats_buffer_) {
    resource_mgr.destroyBuffer(std::move(stats_buffer_));
  }
  if (alloc_buffer_) {
    resource_mgr.destroyBuffer(std::move(alloc_buffer_));
  }

  destroyDynamicBuffersAndImages();
  destroyPipelineResources();
}

void PPLLResources::destroyDynamicBuffersAndImages() {
  RENDER_LOG_SCOPE();
  auto& resource_mgr = device_.getResourceManager();
  if (counts_texture_) {
    resource_mgr.destroyTexture(std::move(counts_texture_));
  }
  if (list_buffer_) {
    resource_mgr.destroyBuffer(std::move(list_buffer_));
  }
  if (payload_buffer_) {
    resource_mgr.destroyBuffer(std::move(payload_buffer_));
  }
}

void PPLLResources::destroyPipelineResources() {
  RENDER_LOG_SCOPE();
  auto& resource_mgr = device_.getResourceManager();
  for (auto& resource : pipeline_resources_) {
    if (resource.pipeline) {
      resource_mgr.destroyPipeline(std::move(resource.pipeline));
    }
    resource.material = nullptr;
  }
}

void PPLLResources::prepareRenderTargets(uint32_t width, uint32_t height) {
  if (image_info_.width != width || image_info_.height != height) {
    updateImageDataUniformBuffer(width, height);
    updateTileUniformBuffer(width, height);
    createOrResizeCountsTexture(width, height);
  }
}

void PPLLResources::updateImageDataUniformBuffer(uint32_t width, uint32_t height) {
  CHECK(image_info_buffer_);
  image_info_.width = width;
  image_info_.height = height;
  image_info_.num_pixels = width * height;
  image_info_buffer_->updateSubData(&image_info_, sizeof(ImageInfo), 0ul);
}

bool PPLLResources::didExternalCountsTextureChange() {
  auto* texture = getCountsTexture();
  bool resource_changed = false;
  if (auto new_image = texture->getResourceHandle(); new_image != counts_image_handle_) {
    counts_image_handle_ = new_image;
    resource_changed = true;
  } else if (auto new_image_view = texture->getViewHandle(counts_view_id_);
             new_image_view != counts_image_view_handle_) {
    counts_image_view_handle_ = new_image_view;
    resource_changed = true;
  }
  return resource_changed;
}

void PPLLResources::setExternalCountsTexture(Texture& texture, uint32_t view_id) {
  external_counts_texture_ = &texture;
  bool resource_changed = didExternalCountsTextureChange();
  if (view_id != counts_view_id_) {
    counts_view_id_ = view_id;
    resource_changed = true;
  }
  if (resource_changed) {
    updateCountsTextureDependencies();
  }
}

void PPLLResources::updateTileUniformBuffer(uint32_t width, uint32_t height) {
  // base tile size, ignoring edge pad with odd size images
  uint32_t tile_width = width / 2;
  uint32_t tile_height = height / 2;

  // TODO: [GFX-110] Add TileBuilder support for tile count driven queue generation
  // gfx::build_tile_queue(
  //     tile_rects_, render_width, render_height, tile_width, tile_height);
  // CHECK_EQ(tile_rects_.size(), 4u);

  uint32_t edge_tile_width = tile_width + (width % 2);
  uint32_t edge_tile_height = tile_height + (height % 2);
  int32_t itile_width = static_cast<int32_t>(tile_width);
  int32_t itile_height = static_cast<int32_t>(tile_height);

  tile_rects_ = {{itile_width, itile_height, edge_tile_width, edge_tile_height},
                 {itile_width, 0, edge_tile_width, tile_height},
                 {0, itile_height, tile_width, edge_tile_height},
                 {0, 0, tile_width, tile_height}};

  // Sort tiles largest to smallest
  // The fragment buffer is not cleared between tiles, instead head buffer pixels are set
  // to 0 by the composite shader.
  // If small tiles render before large tiles, then small tile list records can
  // contaminate the head region of the larger tiles
  std::sort(
      tile_rects_.begin(),
      tile_rects_.end(),
      [](const gfx::Rect2D& a, const gfx::Rect2D& b) { return a.w * a.h > b.w * b.h; });

  // Append full image as a "tile" to use when tiling is disabled by heuristics
  tile_rects_.emplace_back(0, 0, width, height);

  // TODO (scb): Tile generation should be global
  // Update tiles shared UBO
  tile_info_buffer_->updateSubData(
      tile_rects_.data(), sizeof(gfx::Rect2D) * kNumPPLLSharedUboTiles, 0);

  num_pixels_in_largest_tile_ = edge_tile_width * edge_tile_height;
}

uint32_t PPLLResources::getNumPixelsInLargestTile() const {
  return num_pixels_in_largest_tile_;
}

void PPLLResources::createOrResizeCountsTexture(uint32_t width, uint32_t height) {
  Texture* counts_texture = getCountsTexture();
  if (counts_texture && width <= counts_texture->getWidth() &&
      height <= counts_texture->getHeight()) {
    if (external_counts_texture_ && didExternalCountsTextureChange()) {
      updateCountsTextureDependencies();
    }
    return;
  }

  // create dedicated fragment count texture
  if (!counts_texture) {
    counts_texture_ = device_.getResourceManager().createTexture(
        "Fragment Counts",
        width,
        height,
        1,
        PixelFormat::kR32UI,
        1,
        false,
        ImageUsageBits::kStorageBit,
        gfx::get_default_sampler_state_for_format(PixelFormat::kR32UI));
    counts_view_id_ = 0;
    counts_texture = counts_texture_.get();
  } else {
    counts_texture->resize(width, height, 1);
  }

  updateCountsTextureDependencies();
}

void PPLLResources::updateCountsTextureDependencies() {
  // Update material descriptors
  Texture* counts_texture = getCountsTexture();
  auto* material = getPipelineMaterial(PipelineType::kStats);
  material->setImageLoadStoreAttribute(
      "fragment_count_image", *counts_texture, counts_view_id_);
  material->updateDescriptorSets();

  material = getPipelineMaterial(PipelineType::kTileStats);
  material->setImageLoadStoreAttribute(
      "fragment_count_image", *counts_texture, counts_view_id_);
  material->updateDescriptorSets();

  material = getPipelineMaterial(PipelineType::kDebugVis);
  material->setImageLoadStoreAttribute(
      "fragment_count_image", *counts_texture, counts_view_id_);
  // Debug visualizer requires the PPLLRender output_image descriptor
  // so skip updateDescriptorSets

  // Notify dependents
  notifyChanged(NotifyChangedCallback::kCountsImage);
}

void PPLLResources::createOrResizeListBuffers(
    uint64_t list_buffer_size,
    uint64_t payload_buffer_size,
    std::optional<LoggingCallback> oom_logging_cb) {
  auto& resource_mgr = device_.getResourceManager();
  // Fragment list
  if (list_buffer_) {
    if (list_buffer_->getNumBytes() < list_buffer_size) {
      list_buffer_->rebuild(nullptr, list_buffer_size, oom_logging_cb);
      notifyChanged(NotifyChangedCallback::kRecordBuffer);
    }
  } else {
    list_buffer_ = resource_mgr.createBuffer(
        "PPLL Records",
        {BufferType::kUnspecified, list_buffer_size, BufferUsageBits::kStorageBufferBit},
        std::nullopt,  // @TODO(se) buffer allocator
        oom_logging_cb);
    notifyChanged(NotifyChangedCallback::kRecordBuffer);
  }

  // Fragment payload
  if (payload_buffer_size > 0u) {
    if (payload_buffer_) {
      if (payload_buffer_->getNumBytes() < payload_buffer_size) {
        payload_buffer_->rebuild(nullptr, payload_buffer_size, oom_logging_cb);
        notifyChanged(NotifyChangedCallback::kPayloadBuffer);
      }
    } else {
      payload_buffer_ =
          resource_mgr.createBuffer("PPLL Payload",
                                    {BufferType::kUnspecified,
                                     payload_buffer_size,
                                     BufferUsageBits::kStorageBufferBit},
                                    std::nullopt,  // @TODO(se) buffer allocator
                                    oom_logging_cb);
      notifyChanged(NotifyChangedCallback::kPayloadBuffer);
    }
  } else {
    // TODO: Shrink payload if not in use? Combine buffers?
  }
}

const std::vector<Rect2D>& PPLLResources::getTileRects() const {
  return tile_rects_;
}

Texture* PPLLResources::getCountsTexture() const {
  if (external_counts_texture_) {
    return external_counts_texture_;
  } else {
    return counts_texture_.get();
  }
}

uint32_t PPLLResources::getCountsTextureViewId() const {
  return counts_view_id_;
}

const BufferWrapper& PPLLResources::getImageInfoBuffer() const {
  return *image_info_buffer_;
}

const BufferWrapper& PPLLResources::getTileInfoBuffer() const {
  return *tile_info_buffer_;
}

BufferWrapper& PPLLResources::getStatsBuffer() const {
  return *stats_buffer_;
}

BufferWrapper& PPLLResources::getAllocBuffer() const {
  return *alloc_buffer_;
}

BufferWrapper* PPLLResources::getListBuffer() const {
  return list_buffer_.get();
}

BufferWrapper* PPLLResources::getPayloadBuffer() const {
  return payload_buffer_.get();
}

Material* PPLLResources::getPipelineMaterial(PipelineType type) const {
  return pipeline_resources_[type].material.get();
}

Pipeline* PPLLResources::getPipeline(PipelineType type) const {
  return pipeline_resources_[type].pipeline.get();
}

void PPLLResources::addNotifyChangedCallback(NotifyChangedCallback* callback) {
  notify_changed_callbacks_.insert(callback);
}

void PPLLResources::removeNotifyChangedCallback(NotifyChangedCallback* callback) {
  notify_changed_callbacks_.erase(callback);
}

void PPLLResources::notifyChanged(NotifyChangedCallback::Type type) const {
  for (auto* callback : notify_changed_callbacks_) {
    (*callback)(type);
  }
}

}  // namespace gfx
