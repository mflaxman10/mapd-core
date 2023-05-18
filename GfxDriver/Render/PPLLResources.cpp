#include "GfxDriver/Render/PPLLResources.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Objects/TileBuilder.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Render/PPLLConstants.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/Resources/ShaderStorageBuffer.h"
#include "GfxDriver/Resources/Texture.h"
#include "GfxDriver/Resources/UniformBuffer.h"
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
  image_data_ubo_ = resource_mgr.createBuffer("PPLL Image Data UBO",
                                              {gfx::BufferType::kUniformBuffer,
                                               sizeof(ImageData),
                                               gfx::BufferUsageBits::kTransferDestBit});

  // create tiles uniform buffer
  tile_uniform_buffer_ =
      resource_mgr.createBuffer("PPLL Tiles UBO",
                                {gfx::BufferType::kUniformBuffer,
                                 sizeof(gfx::Rect2D) * kNumPPLLSharedUboTiles,
                                 gfx::BufferUsageBits::kTransferDestBit});

  // create stats buffer
  stats_buffer_ = resource_mgr.createBuffer(
      "PPLL Fragment Stats",
      {gfx::BufferType::kShaderStorageBuffer,
       sizeof(PPLLFragmentStats) * kNumPPLLTiles,
       gfx::BufferUsageBits::kTransferSrcBit | gfx::BufferUsageBits::kTransferDestBit});

  // create fragment alloc atomic buffer
  alloc_buffer_ = resource_mgr.createBuffer("PPLL Alloc",
                                            {gfx::BufferType::kShaderStorageBuffer,
                                             sizeof(uint32_t),
                                             gfx::BufferUsageBits::kTransferDestBit});

  // Set static resource descriptors
  auto* stats_buffer = getStatsBuffer();
  auto* image_data_buffer = getImageDataBuffer();
  auto* material = getPipelineMaterial(PPLLResources::PipelineType::kStats);
  material->bindShaderStorageBufferToBlock("PPLL_STAT_COUNTERS_SSBO", stats_buffer);
  material->bindExternalUniformBufferToBlock("IMAGE_DATA_UBO", image_data_buffer);

  material = getPipelineMaterial(PPLLResources::PipelineType::kTileStats);
  material->bindShaderStorageBufferToBlock("PPLL_STAT_COUNTERS_SSBO", stats_buffer);
  material->bindExternalUniformBufferToBlock("IMAGE_TILES_UBO", getTileUniformBuffer());

  material = getPipelineMaterial(PPLLResources::PipelineType::kDebugVis);
  material->bindShaderStorageBufferToBlock("PPLL_STAT_COUNTERS_SSBO", stats_buffer);
  material->bindExternalUniformBufferToBlock("IMAGE_DATA_UBO", image_data_buffer);
}

PPLLResources::~PPLLResources() {
  destroyResources();
}

void PPLLResources::destroyResources() {
  RENDER_LOG_SCOPE();
  auto& resource_mgr = device_.getResourceManager();

  if (image_data_ubo_) {
    resource_mgr.destroyBuffer(std::move(image_data_ubo_));
  }
  if (tile_uniform_buffer_) {
    resource_mgr.destroyBuffer(std::move(tile_uniform_buffer_));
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
  if (image_data_.width != width || image_data_.height != height) {
    updateImageDataUniformBuffer(width, height);
    updateTileUniformBuffer(width, height);
    createOrResizeCountsTexture(width, height);
  }
}

void PPLLResources::updateImageDataUniformBuffer(uint32_t width, uint32_t height) {
  CHECK(image_data_ubo_);
  image_data_.width = width;
  image_data_.height = height;
  image_data_.num_pixels = width * height;
  image_data_ubo_->updateSubData(&image_data_, sizeof(ImageData), 0ul);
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
  tile_uniform_buffer_->updateSubData(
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
      "fragmentCounts", *counts_texture, counts_view_id_);
  material->updateDescriptorSets();

  material = getPipelineMaterial(PipelineType::kTileStats);
  material->setImageLoadStoreAttribute(
      "fragmentCounts", *counts_texture, counts_view_id_);
  material->updateDescriptorSets();

  material = getPipelineMaterial(PipelineType::kDebugVis);
  material->setImageLoadStoreAttribute("fragmentCount", *counts_texture, counts_view_id_);
  // Debug visualizer requires the PPLLRender output_image descriptor
  // so skip updateDescriptorSets

  // Notify dependents
  notifyChanged(NotifyChangedCallback::kCountsImage);
}

void PPLLResources::createOrResizeListBuffers(
    uint64_t list_buffer_size,
    uint64_t payload_buffer_size,
    std::optional<oom_logging_callback> oom_logging_cb) {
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
        {BufferType::kShaderStorageBuffer,
         list_buffer_size,
         BufferUsageBits::kStorageBufferBit | BufferUsageBits::kTransferDestBit},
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
      payload_buffer_ = resource_mgr.createBuffer(
          "PPLL Payload",
          {BufferType::kShaderStorageBuffer,
           payload_buffer_size,
           BufferUsageBits::kStorageBufferBit | BufferUsageBits::kTransferDestBit},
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

UniformBuffer* PPLLResources::getImageDataBuffer() const {
  return static_cast<UniformBuffer*>(image_data_ubo_.get());
}

UniformBuffer* PPLLResources::getTileUniformBuffer() const {
  return static_cast<UniformBuffer*>(tile_uniform_buffer_.get());
}

ShaderStorageBuffer* PPLLResources::getStatsBuffer() const {
  return static_cast<ShaderStorageBuffer*>(stats_buffer_.get());
}

ShaderStorageBuffer* PPLLResources::getAllocBuffer() const {
  return static_cast<ShaderStorageBuffer*>(alloc_buffer_.get());
}

ShaderStorageBuffer* PPLLResources::getListBuffer() const {
  return static_cast<ShaderStorageBuffer*>(list_buffer_.get());
}

ShaderStorageBuffer* PPLLResources::getPayloadBuffer() const {
  return static_cast<ShaderStorageBuffer*>(payload_buffer_.get());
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
