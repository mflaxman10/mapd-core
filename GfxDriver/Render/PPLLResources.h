#pragma once

#include <array>
#include <functional>
#include <iomanip>
#include <memory>
#include <optional>
#include <ostream>
#include <unordered_set>

#include <boost/noncopyable.hpp>

#include "GfxDriver/Objects/TileBuilder.h"
#include "GfxDriver/Resources/ResourcePtr.h"
#include "GfxDriver/Resources/Types.h"
#include "GfxDriver/Types.h"
#include "Shared/EnumBitmaskOps.h"

namespace gfx {

struct PPLLFragmentStats {
  uint64_t num_fragments = 0ull;
  uint64_t num_deep_pixel_fragments = 0ull;
  uint32_t max_fragments_per_pixel = 0u;
  void reset() {
    num_fragments = 0ull;
    num_deep_pixel_fragments = 0ull;
    max_fragments_per_pixel = 0u;
  }
  void print(std::ostream& os, int name_width = 25, int value_width = 11) const {
    auto format = [&](std::string_view name) -> std::ostream& {
      os << std::left << std::setw(name_width) << name << std::right
         << std::setw(value_width);
      return os;
    };
    format("Fragments:") << num_fragments << "\n";
    format("Deep pixel fragments:") << num_deep_pixel_fragments << "\n";
    format("Max fragments per pixel:") << max_fragments_per_pixel;
  }
};

/**
 * PPLLResources class
 *
 * Manages shared resources for per-pixel linked list (PPLL) rendering:
 * - Image data UBO (width, height, num pixels)
 * - Tile data UBO (per tile x, y, width, height)
 * - PPLLFragmentStats SSBO (can accomodate stats per tile)
 * - List record SSBO
 * - Optional payload SSBO
 *
 * Generates the tile vector for tile rendering (TODO: extract and generalize)
 *
 * Manages fragment counts image for accumulating counts
 *  - Can be set to an externally supplied texture with view index for aliasing
 *    existing resources
 *  - Created automatically if no external texture is provided
 *
 * Takes ownership of the Stats, TileStats, and DebugVisualization Materials and Pipelines
 *  - Must be supplied by the application (TODO: Gfx shader library)
 *  - Updates descriptors as needed
 *  - Handles resource destruction
 *
 * Descriptor update notification callbacks
 *  - Applications can register a notification callback for resource size changes
 *    This is necessary to update resource bindings in descriptor sets, and is used
 *    by PPLLRender to automatically update the count, capture, and composite
 *    Materials
 **/

class PPLLResources : private boost::noncopyable {
 public:
  enum PipelineType { kStats, kTileStats, kDebugVis };
  static constexpr int kNumPipelines = 3;

  struct PipelineResources {
    std::unique_ptr<Material> material;
    resource_ptr<ComputePipeline> pipeline;
  };

  // Callback invoked when a resource changes such that a descriptor binding
  // becomes invalid (eg resizing the counts texture)
  class NotifyChangedCallback {
   public:
    enum Type { kCountsImage, kRecordBuffer, kPayloadBuffer };
    NotifyChangedCallback(std::function<void(Type)> fn) : fn_{fn} {}
    void operator()(Type r) { fn_(r); }

   private:
    std::function<void(Type)> fn_;
  };

  explicit PPLLResources(const DeviceContext& device,
                         PipelineResources&& stats_pipeline_resources,
                         PipelineResources&& tile_stats_pipeline_resources,
                         PipelineResources&& debug_vis_pipeline_resources);
  ~PPLLResources();

  // Update ImageData, Tiles, and counts texture
  // If an external counts texture is not set create a local one
  void prepareRenderTargets(uint32_t width, uint32_t height);

  const std::vector<Rect2D>& getTileRects() const;
  uint32_t getNumPixelsInLargestTile() const;

  // Provide a texture to use for counts image
  // view_id enables aliasing an RGBA image
  void setExternalCountsTexture(Texture& texture, uint32_t view_id);

  // Allocate storage for lists (payload is optional)
  void createOrResizeListBuffers(uint64_t list_buffer_size,
                                 uint64_t payload_buffer_size,
                                 std::optional<oom_logging_callback> oom_logging_cb);

  // Destroy all resources (pipelines, materials, buffers, images)
  void destroyResources();

  // Destroy dynamically sized expensive resources
  // fragment and payload buffer
  void destroyDynamicBuffersAndImages();

  //
  // Global static resources
  //
  Texture* getCountsTexture() const;
  uint32_t getCountsTextureViewId() const;
  UniformBuffer* getTileUniformBuffer() const;
  UniformBuffer* getImageDataBuffer() const;
  ShaderStorageBuffer* getStatsBuffer() const;

  // for global atomic to acquire list index during capture
  ShaderStorageBuffer* getAllocBuffer() const;

  //
  // Global dynamic resources (payload is optional)
  //
  ShaderStorageBuffer* getListBuffer() const;
  ShaderStorageBuffer* getPayloadBuffer() const;

  //
  // Material and Pipeline access
  //
  Material* getPipelineMaterial(PipelineType pipeline_type) const;
  Pipeline* getPipeline(PipelineType pipeline_type) const;

  //
  // Notification callbacks
  //
  void addNotifyChangedCallback(NotifyChangedCallback* callback);
  void removeNotifyChangedCallback(NotifyChangedCallback* callback);

 private:
  const DeviceContext& device_;

  // image tiles
  std::vector<Rect2D> tile_rects_;
  uint32_t num_pixels_in_largest_tile_;

  // static resources (created in constructor)
  BufferWrapperUqPtr tile_uniform_buffer_;
  BufferWrapperUqPtr stats_buffer_;
  BufferWrapperUqPtr alloc_buffer_;

  // dynamic resources (resolution / count dependent)
  resource_ptr<Texture> counts_texture_;
  uint32_t counts_view_id_;
  Texture* external_counts_texture_;
  // used to check if external resource changed
  ResourceHandle counts_image_handle_;
  ResourceHandle counts_image_view_handle_;

  BufferWrapperUqPtr list_buffer_;
  BufferWrapperUqPtr payload_buffer_;

  // materials and pipelines
  std::array<PipelineResources, kNumPipelines> pipeline_resources_;

  // Image data shared UBO
  struct ImageData {
    uint32_t width = 0u;
    uint32_t height = 0u;
    uint32_t num_pixels = 0u;
  };
  ImageData image_data_;
  BufferWrapperUqPtr image_data_ubo_;

  std::unordered_set<NotifyChangedCallback*> notify_changed_callbacks_;

  void destroyPipelineResources();
  void updateImageDataUniformBuffer(uint32_t width, uint32_t height);
  void updateTileUniformBuffer(uint32_t width, uint32_t height);
  void createOrResizeCountsTexture(uint32_t width, uint32_t height);
  bool didExternalCountsTextureChange();
  void updateCountsTextureDependencies();
  void notifyChanged(NotifyChangedCallback::Type type) const;
};

}  // namespace gfx
