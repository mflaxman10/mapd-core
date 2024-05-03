#include "GfxDriver/Render/PPLLRender.h"

#include <iostream>

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Objects/TileBuilder.h"
#include "GfxDriver/Pipeline/Material.h"
#include "GfxDriver/Pipeline/Pipeline.h"
#include "GfxDriver/Render/PPLLConstants.h"
#include "GfxDriver/Render/shaders/PPLL/ppllCommon.h"
#include "GfxDriver/RenderError.h"
#include "GfxDriver/Resources/Texture.h"
#include "GfxDriver/Utils/LoggingUtils.h"
#include "Logger/Logger.h"
#include "Shared/measure.h"

namespace gfx {

// Dev mode compile constants
constexpr bool kPrintPPLLStats = false;
constexpr bool kAllowBatching = true;
constexpr bool kAllowTiling = true;
static std::vector<uint32_t> tile_indices = {0, 1, 2, 3};
static std::vector<uint32_t> image_tile_index = {kNumPPLLTiles};

// Stats formatter
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunneeded-internal-declaration"
#endif
auto& stats_stream = std::cout;
static StreamStatFormatter print_stat(stats_stream);
#ifdef __clang__
#pragma clang diagnostic pop
#endif

PPLLRender::PPLLRender(const DeviceContext& device,
                       PPLLResources& global_resources,
                       const bool enable_tiling,
                       const bool enable_batching,
                       const bool enable_2_stage_comp,
                       const uint32_t initial_comp_array_size)
    : device_{device}
    , global_resources_{global_resources}
    , enable_tiling_{enable_tiling}
    , enable_batching_{enable_batching}
    , enable_2_stage_comp_{enable_2_stage_comp}
    , initial_comp_array_size_{initial_comp_array_size}
    // limit composite shader sort (ID) array size to half shared memory size
    , comp_array_size_limit_{(device.getLimits().max_compute_shared_memory_size / 8) / 2}
    , render_width_{0u}
    , render_height_{0u}
    , output_rgb_texture_{nullptr}
    , num_primitives_{0u}
    , color_output_mode_{ColorOutputMode::kNormal}
    , using_tiles_{false}
    , using_batches_{false}
    , max_tile_fragment_count_{0u}
    , current_comp_specialization_size_{0u} {
  if (enable_2_stage_comp_) {
    CHECK_GT(initial_comp_array_size_, 0u);
  }
  resources_changed_cb_ = std::make_unique<PPLLResources::NotifyChangedCallback>(
      [this](PPLLResources::NotifyChangedCallback::Type t) {
        using Type = PPLLResources::NotifyChangedCallback::Type;
        switch (t) {
          case Type::kCountsImage:
            is_descriptor_dirty_.setAll();
            break;
          case Type::kRecordBuffer:
          case Type::kPayloadBuffer:
            is_descriptor_dirty_[DescriptorBits::kCapture] = true;
            is_descriptor_dirty_[DescriptorBits::kComposite] = true;
            break;
        }
      });
  global_resources_.addNotifyChangedCallback(resources_changed_cb_.get());
}

PPLLRender::~PPLLRender() {
  global_resources_.removeNotifyChangedCallback(resources_changed_cb_.get());
}

void PPLLRender::setPipelineResources(PipelineResources&& count_resources,
                                      PipelineResources&& capture_resources,
                                      PipelineResources&& composite_resources) {
  pipeline_resources_[PipelineType::kCount] = std::move(count_resources);
  pipeline_resources_[PipelineType::kCapture] = std::move(capture_resources);
  pipeline_resources_[PipelineType::kComposite] = std::move(composite_resources);

  auto gpu_id = device_.getGpuId();
  for (auto const& resource : pipeline_resources_) {
    CHECK(resource.material);
    CHECK(resource.pipeline);
    CHECK_EQ(resource.material->getDeviceContext().getGpuId(), gpu_id);
    CHECK_EQ(resource.pipeline->getDeviceContext().getGpuId(), gpu_id);
  }

  // Bind static resources
  capture_resources.material->bindShaderStorageBufferToBlock(
      "PPLL_ALLOC_SSBO", global_resources_.getAllocBuffer());

  if (!enable_tiling_) {
    auto const& image_info_buffer = global_resources_.getImageInfoBuffer();
    capture_resources.material->bindExternalUniformBufferToBlock("IMAGE_INFO_UBO",
                                                                 image_info_buffer);
    composite_resources.material->bindExternalUniformBufferToBlock("IMAGE_INFO_UBO",
                                                                   image_info_buffer);
  }
  is_descriptor_dirty_.setAll();
  current_comp_specialization_size_ = 0u;
}

void PPLLRender::renderBegin(const uint32_t render_width,
                             const uint32_t render_height,
                             Texture& output_rgb_texture,
                             DrawPrimitivesCB draw_callback,
                             uint32_t num_primitives,
                             ColorOutputMode color_ouput_mode) {
  VLOG(1) << "Begin PPLL render for " << num_primitives << " primitives";
  CHECK(draw_callback);
  for (auto const& resource : pipeline_resources_) {
    CHECK(resource.material);
    CHECK(resource.pipeline);
  }

  draw_callback_ = draw_callback;

  render_width_ = render_width;
  render_height_ = render_height;
  output_rgb_texture_ = &output_rgb_texture;
  num_primitives_ = num_primitives;
  color_output_mode_ = color_ouput_mode;

  max_tile_fragment_count_ = 0u;
}

void PPLLRender::updateCountDescriptorSets() {
  // Stats material
  if (enable_tiling_) {
    global_resources_.getPipelineMaterial(PPLLResources::PipelineType::kTileStats)
        ->updateDescriptorSets();
    global_resources_
        .getPipelineMaterial(PPLLResources::PipelineType::kTileStatsCountOnly)
        ->updateDescriptorSets();
  } else {
    global_resources_.getPipelineMaterial(PPLLResources::PipelineType::kStats)
        ->updateDescriptorSets();
  }

  // Count material
  auto* material = pipeline_resources_[PipelineType::kCount].material;
  if (is_descriptor_dirty_[DescriptorBits::kCount]) {
    material->setImageLoadStoreAttribute("fragment_count_image",
                                         *global_resources_.getCountsTexture(),
                                         global_resources_.getCountsTextureViewId());
    is_descriptor_dirty_[DescriptorBits::kCount] = false;
  }
  material->updateDescriptorSets();
}

void PPLLRender::updateCaptureAndCompositeDescriptorSets() {
  auto const& stats_buffer = global_resources_.getStatsBuffer();
  auto const& image_info_buffer = global_resources_.getImageInfoBuffer();
  auto const& tile_info_buffer = global_resources_.getTileInfoBuffer();
  auto* counts_texture = global_resources_.getCountsTexture();
  auto counts_view_id = global_resources_.getCountsTextureViewId();
  auto* list_buffer = global_resources_.getListBuffer();
  auto* payload_buffer = global_resources_.getPayloadBuffer();

  // Capture material
  auto* material = pipeline_resources_[PipelineType::kCapture].material;
  if (is_descriptor_dirty_[DescriptorBits::kCapture]) {
    material->setImageLoadStoreAttribute(
        "fragment_count_image", *counts_texture, counts_view_id);
    if (enable_tiling_) {
      material->bindExternalUniformBufferToBlock("IMAGE_TILES_UBO", tile_info_buffer);
    } else {
      material->bindExternalUniformBufferToBlock("IMAGE_INFO_UBO", image_info_buffer);
    }
    material->bindShaderStorageBufferToBlock("PPLL_RECORDS_SSBO", *list_buffer);
    if (payload_buffer) {
      material->bindShaderStorageBufferToBlock("PPLL_PAYLOAD_SSBO", *payload_buffer);
    }
    is_descriptor_dirty_[DescriptorBits::kCapture] = false;
  }
  material->updateDescriptorSets();

  // Composite material
  material = pipeline_resources_[PipelineType::kComposite].material;
  if (is_descriptor_dirty_[DescriptorBits::kComposite]) {
    material->setImageLoadStoreAttribute(
        "fragment_count_image", *counts_texture, counts_view_id);
    material->bindShaderStorageBufferToBlock("PPLL_STATS_SSBO", stats_buffer);
    material->bindExternalUniformBufferToBlock("IMAGE_INFO_UBO", image_info_buffer);
    if (enable_tiling_) {
      material->bindExternalUniformBufferToBlock("IMAGE_TILES_UBO", tile_info_buffer);
    }
    material->bindShaderStorageBufferToBlock("PPLL_RECORDS_SSBO", *list_buffer);
    if (payload_buffer) {
      material->bindShaderStorageBufferToBlock("PPLL_PAYLOAD_SSBO", *payload_buffer);
    }
    is_descriptor_dirty_[DescriptorBits::kComposite] = false;
  }
  material->updateDescriptorSets();
}

void PPLLRender::drawStatsVisualization() {
  auto* material =
      global_resources_.getPipelineMaterial(PPLLResources::PipelineType::kDebugVis);
  auto* pipeline = global_resources_.getPipeline(PPLLResources::PipelineType::kDebugVis);

  material->setUniformAttribute(
      "visualize_mode",
      static_cast<int>(color_output_mode_) -
          static_cast<int>(PPLLRender::ColorOutputMode::kBeginStatsVis));
  material->setImageLoadStoreAttribute("output_image", *output_rgb_texture_);

  material->updateDescriptorSets();

  if (enable_tiling_) {
    // Update stats buffer with aggregated tile stats for normalized count display
    global_resources_.getStatsBuffer().updateSubData(
        &fragment_stats_, sizeof(PPLLFragmentStats), 0u);
  }

  auto subgroup_size = device_.getLimits().subgroup_size;

  device_.getCommandList()
      .pushLabel("Debug Viz")
      .imageMemoryBarrier(*output_rgb_texture_,
                          ImageMemoryBarrierType::kImageLayout,
                          ImageLayout::kGeneral)
      .dispatchCompute(*pipeline,
                       0u,
                       (render_width_ + subgroup_size - 1) / subgroup_size,
                       render_height_,
                       1u)
      .imageMemoryBarrier(*output_rgb_texture_,
                          ImageMemoryBarrierType::kImageLayout,
                          ImageLayout::kAttachment)
      .popLabel()
      .flush("Debug Vis", CommandList::SubmitType::kWaitComplete);
}

bool PPLLRender::countFragmentsAndComputeStats() {
  VLOG(1) << "Count fragments and compute stats";
  updateCountDescriptorSets();

  // clear the per-pixel fragment counts image
  // TODO: more granular layout / barrier control. clearTexture can be heavy and
  // doesn't _guarantee_ a safe and efficient barrier setup
  auto& cmd_list = device_.getCommandList();
  auto& counts_texture = *global_resources_.getCountsTexture();
  cmd_list.clearTexture(counts_texture, ImageLayout::kGeneral)
      .flush("Clear counts", CommandList::SubmitType::kWaitComplete);

  draw_callback_(cmd_list,
                 "Count fragments",
                 *pipeline_resources_[PipelineType::kCount].pipeline,
                 num_primitives_,
                 0u);

#if 1
  cmd_list.flush("Draw primitives (counting pass)",
                 CommandList::SubmitType::kWaitComplete);
#else
  cmd_list.imageMemoryBarrier(counts_texture,
                              gfx::ImageMemoryBarrierType::kFragmentShaderToCompute);
  if constexpr (kPrintPPLLStats) {
    // wait for draw to complete before grabbing start time
    cmd_list.flush("Stats flush");
  }
#endif

  auto subgroup_size = device_.getLimits().subgroup_size;
  auto stats_clock_start = timer_start();
  auto const& stats_buffer = global_resources_.getStatsBuffer().getBuffer();

  if (enable_tiling_) {
    //
    // Get fragment count stats per tile
    //
    auto& tile_rects = global_resources_.getTileRects();
    auto& tile_stats_pipeline =
        *global_resources_.getPipeline(PPLLResources::PipelineType::kTileStats);

    cmd_list.fillBuffer(stats_buffer, 0u, sizeof(PPLLFragmentStats) * kNumPPLLTiles);

    cmd_list.pushLabel("tile stats");
    for (auto tile_index : tile_indices) {
      cmd_list
          .setPushConstantUInt32(tile_stats_pipeline,
                                 "tileIndex",
                                 gfx::ShaderStageBits::kCompute,
                                 tile_index)
          .dispatchCompute(tile_stats_pipeline,
                           0u,
                           (tile_rects[tile_index].w + subgroup_size - 1) / subgroup_size,
                           tile_rects[tile_index].h,
                           1u);
    }
    cmd_list.popLabel().flush("Stats compute",
                              gfx::CommandList::SubmitType::kWaitComplete);

    //
    // Read tile stats and aggregate into full image stats
    //
    std::vector<PPLLFragmentStats> tile_stats(kNumPPLLTiles);
    global_resources_.getStatsBuffer().getData(tile_stats.data(),
                                               sizeof(PPLLFragmentStats) * kNumPPLLTiles);

    fragment_stats_.reset();
    for (auto const& stats : tile_stats) {
      max_tile_fragment_count_ =
          std::max(max_tile_fragment_count_, stats.total_fragment_count);
      fragment_stats_.total_fragment_count += stats.total_fragment_count;
      fragment_stats_.deep_pixel_fragment_count += stats.deep_pixel_fragment_count;
      fragment_stats_.max_fragment_count =
          std::max(fragment_stats_.max_fragment_count, stats.max_fragment_count);
    }

  } else {
    auto& stats_pipeline =
        *global_resources_.getPipeline(PPLLResources::PipelineType::kStats);
    cmd_list.fillBuffer(stats_buffer, 0u, sizeof(PPLLFragmentStats))
        .pushLabel("stats")
        .dispatchCompute(stats_pipeline,
                         0u,
                         (render_width_ + subgroup_size - 1) / subgroup_size,
                         render_height_,
                         1u)
        .popLabel();
    cmd_list.flush("Stats compute", gfx::CommandList::SubmitType::kWaitComplete);

    global_resources_.getStatsBuffer().getData(&fragment_stats_,
                                               sizeof(PPLLFragmentStats));
  }

  uint64_t stats_time = 0;
  if constexpr (kPrintPPLLStats) {
    stats_time =
        timer_stop<std::chrono::steady_clock::time_point, std::chrono::microseconds>(
            stats_clock_start);
  }

  if constexpr (kPrintPPLLStats) {
    stats_stream << "num primitives: " << num_primitives_ << std::endl;
    stats_stream << "\nFragment stats:\n";
    print_stat("  compute and cpu time", stats_time, " (us)");
  }

  // Check for stats count visualization before 0 fragments to
  // ensure the image is cleared
  if ((color_output_mode_ >= ColorOutputMode::kBeginStatsVis) &&
      (color_output_mode_ < ColorOutputMode::kBeginCompVis)) {
    drawStatsVisualization();
    return false;
  }

  // Check for 0 fragments
  if (fragment_stats_.total_fragment_count == 0u) {
    return false;
  }

  return true;
}

#define PRINT_BATCH_COUNT_STATS false

uint64_t PPLLRender::computeMaxFragmentCountPerBatch(
    const std::vector<uint32_t>& num_primitives_per_batch,
    bool use_deep_pixel_count) {
  auto& cmd_list = device_.getCommandList();
  auto& batch_counts_texture = *global_resources_.getBatchCountsTexture();
  auto batch_counts_view_id = global_resources_.getBatchCountsTextureViewId();

  auto* count_material = pipeline_resources_[PipelineType::kCount].material;
  count_material->setImageLoadStoreAttribute(
      "fragment_count_image", batch_counts_texture, batch_counts_view_id);
  count_material->updateDescriptorSets();
  is_descriptor_dirty_[DescriptorBits::kCount] = true;

  // TODO(scb): using deep pixel count causes some test failures. Symptom of a deeper PPLL
  // issue?
  // global_resources_.getPipelineMaterial(PPLLResources::PipelineType::kTileStatsCountOnly)
  //     ->setUniformAttribute("use_deep_pixel_count", use_deep_pixel_count);
  global_resources_.getPipelineMaterial(PPLLResources::PipelineType::kTileStatsCountOnly)
      ->setUniformAttribute("use_deep_pixel_count", false);

  auto stats_clock_start = timer_start();
  uint64_t max_fragments = 0;
  uint32_t start_primitive = 0;
  for (auto num_primitives : num_primitives_per_batch) {
    cmd_list.clearTexture(batch_counts_texture, ImageLayout::kGeneral)
        .imageMemoryBarrier(batch_counts_texture,
                            ImageMemoryBarrierType::kTransferToFragmentShader);

    draw_callback_(cmd_list,
                   "Count fragments",
                   *pipeline_resources_[PipelineType::kCount].pipeline,
                   num_primitives,
                   start_primitive);

    cmd_list.imageMemoryBarrier(batch_counts_texture,
                                gfx::ImageMemoryBarrierType::kFragmentShaderToCompute);

    auto subgroup_size = device_.getLimits().subgroup_size;
    auto const& stats_buffer = global_resources_.getStatsBuffer().getBuffer();

    //
    // Get fragment count stats per tile
    //
    auto& tile_rects = global_resources_.getTileRects();
    auto& tile_stats_pipeline =
        *global_resources_.getPipeline(PPLLResources::PipelineType::kTileStatsCountOnly);

    cmd_list.fillBuffer(stats_buffer, 0u, sizeof(PPLLFragmentStats) * kNumPPLLTiles);

    cmd_list.pushLabel("tile stats");
    for (auto tile_index : tile_indices) {
      cmd_list
          .setPushConstantUInt32(tile_stats_pipeline,
                                 "tileIndex",
                                 gfx::ShaderStageBits::kCompute,
                                 tile_index)
          .dispatchCompute(tile_stats_pipeline,
                           0u,
                           (tile_rects[tile_index].w + subgroup_size - 1) / subgroup_size,
                           tile_rects[tile_index].h,
                           1u);
    }
    cmd_list.popLabel().flush("Stats compute",
                              gfx::CommandList::SubmitType::kWaitComplete);
    //
    // Read tile stats and aggregate into full image stats
    //
    std::vector<PPLLFragmentStats> tile_stats(kNumPPLLTiles);
    global_resources_.getStatsBuffer().getData(tile_stats.data(),
                                               sizeof(PPLLFragmentStats) * kNumPPLLTiles);

    for (auto const& stats : tile_stats) {
      max_fragments = std::max(stats.total_fragment_count, max_fragments);
    }
  }
  auto total_time = timer_stop_microseconds(stats_clock_start);
  VLOG(1) << "Max batch fragment count time: " << total_time;
#if PRINT_BATCH_COUNT_STATS
  std::cout << "Num batches                 : " << num_primitives_per_batch.size()
            << std::endl;
  std::cout << "Batch fragment counts time  : " << total_time << std::endl;
  std::cout << "Max fragments per batch     : " << max_fragments << std::endl;
#endif
  return max_fragments;
}

void PPLLRender::prepareStorage(size_t payload_size,
                                const std::vector<uint32_t>& num_primitives_per_batch) {
  VLOG(1) << "Prepare storage";
  //
  // Compute fragment buffer sizes (full render vs tiled)
  //
  uint64_t image_fragment_count_to_use = payload_size
                                             ? fragment_stats_.total_fragment_count
                                             : fragment_stats_.deep_pixel_fragment_count;

  uint32_t num_render_pixels = render_width_ * render_height_;
  auto num_big_tile_pixels = global_resources_.getNumPixelsInLargestTile();

  uint64_t full_list_buffer_size =
      (num_render_pixels + image_fragment_count_to_use) * sizeof(uint64_t);
  uint64_t tiled_list_buffer_size =
      (num_big_tile_pixels + max_tile_fragment_count_) * sizeof(uint64_t);

  uint64_t full_payload_buffer_size = image_fragment_count_to_use * payload_size;
  uint64_t tiled_payload_buffer_size = max_tile_fragment_count_ * payload_size;

  float fragment_to_primitive_ratio = static_cast<float>(image_fragment_count_to_use) /
                                      static_cast<float>(num_primitives_);

  //
  // Apply batching and tiling heuristics
  //
  // Determine if we're batching
  using_batches_ = kAllowBatching && enable_batching_ &&
                   num_primitives_per_batch.size() > 1 &&
                   fragment_stats_.max_fragment_count > initial_comp_array_size_;

  // Check for tiling using poly count to fragment count ratio and memory size
  using_tiles_ = kAllowTiling && enable_tiling_ &&
                 (fragment_to_primitive_ratio > kMaxPPLLFragmentCountToPolyRatio ||
                  full_list_buffer_size > kMaxPPLLFullFragmentBufferSize);

  // Compute max fragment count in any batch
  uint64_t max_fragments_per_batch = 0;
  if (using_batches_ && using_tiles_) {
    max_fragments_per_batch =
        computeMaxFragmentCountPerBatch(num_primitives_per_batch, !payload_size);

    // Update list and payload buffer sizes
    tiled_list_buffer_size =
        (num_big_tile_pixels + max_fragments_per_batch) * sizeof(uint64_t);
    tiled_payload_buffer_size = max_fragments_per_batch * payload_size;
#if PRINT_BATCH_COUNT_STATS
    std::cout << "Max tile fragment count     : " << max_tile_fragment_count_
              << std::endl;
    std::cout << "List buffer size (original) : "
              << max_tile_fragment_count_ * sizeof(uint64_t) << std::endl;
    std::cout << "List buffer size (batches)  : "
              << max_fragments_per_batch * sizeof(uint64_t) << std::endl;
#endif
  }

  // Assign list and payload buffer sizes and tile indices to use
  uint64_t list_buffer_size, payload_buffer_size;
  if (using_tiles_) {
    list_buffer_size = tiled_list_buffer_size;
    payload_buffer_size = tiled_payload_buffer_size;
  } else {
    list_buffer_size = full_list_buffer_size;
    payload_buffer_size = full_payload_buffer_size;
  }

  auto log_stats = [&, this](StreamStatFormatter& log_stat) {
    log_stat("  Max tile fragments", max_tile_fragment_count_);
    log_stat("  Total fragments", image_fragment_count_to_use);
    log_stat("  Max fragments per pixel", fragment_stats_.max_fragment_count);
    log_stat("  Fragment to primitive ratio", fragment_to_primitive_ratio);
    log_stat("  Using tiles", using_tiles_);
    log_stat("  Using batches", using_batches_);
    if (using_tiles_) {
      if (using_batches_) {
        log_stat("  Max fragments per batch", max_fragments_per_batch);
      }
      log_stat << "Fragment storage (bytes)\n";
      log_stat("  List heads", num_big_tile_pixels * sizeof(uint64_t));
      log_stat("  List records", max_tile_fragment_count_ * sizeof(uint64_t));
      if (payload_size) {
        log_stat("  Payloads", tiled_payload_buffer_size);
      }
      log_stat("  Total", tiled_list_buffer_size);
    } else {
      log_stat << "\nFragment storage (bytes)\n";
      log_stat("  List heads", num_render_pixels * sizeof(uint64_t));
      log_stat("  List records", image_fragment_count_to_use * sizeof(uint64_t));
      if (payload_size) {
        log_stat("  Payloads", full_payload_buffer_size);
      }
      log_stat("  Total", full_list_buffer_size + full_payload_buffer_size);
    }
  };

  if constexpr (kPrintPPLLStats) {
    log_stats(print_stat);
  }

  //
  // sanity check buffer sizes
  //
  auto max_ssbo_size = device_.getLimits().max_shader_storage_buffer_size;
  RUNTIME_EX_ASSERT(list_buffer_size <= max_ssbo_size,
                    "PPLL list buffer size of " + std::to_string(list_buffer_size) +
                        " exceeds max SSBO size of " + std::to_string(max_ssbo_size));

  RUNTIME_EX_ASSERT(payload_buffer_size <= max_ssbo_size,
                    "PPLL payload buffer size of " + std::to_string(payload_buffer_size) +
                        " exceeds max SSBO size of " + std::to_string(max_ssbo_size));

  // Check against available memory
  // If insufficient, throw an OutOfGpuMemory error to trigger a renderer clear_gpu
  auto mem_budget = device_.getMemoryBudget();
  if (list_buffer_size > mem_budget.available) {
    throw gfx::OutOfGpuMemoryError("PPLL list buffer size of " +
                                   std::to_string(list_buffer_size) +
                                   " exceeds currently available GPU memory: " +
                                   std::to_string(mem_budget.available));
  }
  if (payload_buffer_size > mem_budget.available) {
    throw gfx::OutOfGpuMemoryError("PPLL payload buffer size of " +
                                   std::to_string(payload_buffer_size) +
                                   " exceeds currently available GPU memory: " +
                                   std::to_string(mem_budget.available));
  }
  if (list_buffer_size + payload_buffer_size > mem_budget.available) {
    throw gfx::OutOfGpuMemoryError(
        "Combined PPLL list buffer size and payload buffer size of " +
        std::to_string(list_buffer_size + payload_buffer_size) +
        " exceeds currently available GPU memory: " +
        std::to_string(mem_budget.available));
  }

  //
  // Allocate / resize the list record buffer and optionally the payload buffer
  //
  std::optional<gfx::LoggingCallback> oom_logging_cb = std::nullopt;
  if (VLOGGING(1)) {  // Always log stats if verbose logging enabled
    std::stringstream ss;
    StreamStatFormatter string_logger(ss);
    log_stats(string_logger);
    VLOG(1) << "PPLL stats\n" << ss.str();
  } else {  // Log stats on OOM
    oom_logging_cb = [&](std::ostream& os) {
      os << "PPLL stats\n\n";
      StreamStatFormatter oom_logger(os);
      log_stats(oom_logger);
    };
  }
  global_resources_.createOrResizeListBuffers(
      list_buffer_size, payload_buffer_size, oom_logging_cb);
}

//
// Capture and Composite
//
void PPLLRender::captureAndComposite(
    const std::vector<uint32_t>& num_primitives_per_batch) {
  VLOG(1) << "Capture and composite fragments";
  if (using_batches_) {
    VLOG(1) << "  num batches: " << num_primitives_per_batch.size();
  }

  updateCaptureAndCompositeDescriptorSets();

  auto& cmd_list = device_.getCommandList();
  auto* list_buffer = global_resources_.getListBuffer();
  auto* payload_buffer = global_resources_.getPayloadBuffer();

  //
  // Update composite fragments material
  //
  pipeline_resources_[PipelineType::kComposite].material->setUniformAttribute(
      "colorOutputMode", static_cast<int>(color_output_mode_));

  //
  // Clear fragment buffer heads
  //
  cmd_list.pushLabel("Clear list heads")
      .fillBuffer(list_buffer->getBuffer(),
                  0u,
                  using_tiles_
                      ? global_resources_.getNumPixelsInLargestTile() * sizeof(uint64_t)
                      : render_width_ * render_height_ * sizeof(uint64_t))
      .bufferMemoryBarrier(list_buffer->getBuffer(),
                           gfx::BufferMemoryBarrierType::kTransferToCompute)
      .popLabel();

  //
  // Capture and composite a batch of draw calls
  //
  PPLLResolveStats resolve_stats;
  static_assert(sizeof(resolve_stats) <= sizeof(PPLLFragmentStats));

  //
  // Batch lambda
  //
  // Clear stats and alloc buffers
  // Set batch offset push constant for DrawID offset
  // Set tile index for capture and comp shaders via push constant
  // Draw primitives capturing fragments
  // Composite fragments with default sort array size
  // if 2-stage composite enabled:
  //   Read back composite stats and check for sort array size overflow
  //   If overflow occurred, run a specialized composite with max fragments unique IDs
  uint32_t max_sort_array_items = 0u;
  uint32_t max_complex_pixel_count = 0u;
  auto& alloc_buffer = global_resources_.getAllocBuffer();
  auto const& stats_buffer = global_resources_.getStatsBuffer();
  auto& counts_texture = *global_resources_.getCountsTexture();
  auto& capture_pipeline = *pipeline_resources_[PipelineType::kCapture].pipeline;
  auto& composite_pipeline = *pipeline_resources_[PipelineType::kComposite].pipeline;
  auto subgroup_size = device_.getLimits().subgroup_size;

  auto process_batch = [&](DrawPrimitivesCB draw_callback,
                           uint32_t batch_size,
                           uint32_t batch_offset,
                           const gfx::Rect2D& tile,
                           uint32_t tile_index) {
    CHECK_NE(batch_size, 0u);
    // Clear buffers alloc and stats buffers
    cmd_list.fillBuffer(alloc_buffer.getBuffer(), 0u, sizeof(uint32_t))
        .fillBuffer(stats_buffer.getBuffer(), 0u, sizeof(PPLLResolveStats))
        .bufferMemoryBarrier(alloc_buffer.getBuffer(),
                             gfx::BufferMemoryBarrierType::kTransferToFragmentShader)
        .bufferMemoryBarrier(stats_buffer.getBuffer(),
                             gfx::BufferMemoryBarrierType::kTransferToFragmentShader);

    // Set push constants for this command buffer
    if (enable_batching_) {
      cmd_list.setPushConstantUInt32(capture_pipeline,
                                     "batchOffset",
                                     gfx::ShaderStageBits::kVertex,
                                     batch_offset,
                                     0u);
    }
    if (enable_tiling_) {
      cmd_list.setPushConstantUInt32(
          capture_pipeline,
          "tileIndex",
          gfx::ShaderStageBits::kFragment | gfx::ShaderStageBits::kCompute,
          tile_index,
          kTileIndexPushConstantOffset);
    }

    // Draw polygons and capture fragments
    draw_callback(
        cmd_list, "Capture fragments", capture_pipeline, batch_size, batch_offset);

    cmd_list.bufferMemoryBarrier(list_buffer->getBuffer(),
                                 gfx::BufferMemoryBarrierType::kFragmentShaderToCompute);
    if (payload_buffer) {
      cmd_list.bufferMemoryBarrier(
          payload_buffer->getBuffer(),
          gfx::BufferMemoryBarrierType::kFragmentShaderToCompute);
    }

    // Composite fragments
    // TODO: replace flush with memory barrier if 2-stage disabled
    cmd_list.pushLabel("Comp fragments 1")
        .dispatchCompute(composite_pipeline,
                         kDefaultComposite,
                         (tile.w + subgroup_size - 1) / subgroup_size,
                         tile.h,
                         1u)
        .popLabel()
        .flush("Capture and comp", gfx::CommandList::SubmitType::kWaitComplete);

    if (enable_2_stage_comp_) {
      // Get stats to check for sort array overflow
      stats_buffer.getData(&resolve_stats, sizeof(PPLLResolveStats));
      if constexpr (kPrintPPLLStats) {
        max_sort_array_items =
            std::max(max_sort_array_items, resolve_stats.max_unique_ids);
        if (resolve_stats.overflow_pixel_count) {
          print_stat("  num overflow pixels", resolve_stats.overflow_pixel_count);
        }
      }

      //
      // Handle sort array overflow
      //
      if (resolve_stats.overflow_pixel_count > 0) {
        // Create a new specialization
        // The only upper bound we have is max fragments per pixel so use that
        // only build a new specialization if the old one is non-existent or was too small
        uint32_t specialization_size =
            std::min(fragment_stats_.max_fragment_count, comp_array_size_limit_);
        const bool is_max_specialization_size =
            specialization_size == comp_array_size_limit_;
        if (current_comp_specialization_size_ < specialization_size) {
          struct {
            uint32_t size;
            uint32_t is_overflow;
          } spec_constants;
          spec_constants.size = specialization_size;
          spec_constants.is_overflow = 1;
          static_cast<ComputePipeline*>(
              pipeline_resources_[PipelineType::kComposite].pipeline)
              ->createSpecialization(
                  kOverflowComposite, &spec_constants, sizeof(spec_constants));
          current_comp_specialization_size_ = specialization_size;
          if constexpr (kPrintPPLLStats) {
            print_stat("  new specialization size", current_comp_specialization_size_);
          }
        }

        if (is_max_specialization_size) {
          // Clear the stats so we can detect pixels that exceed shared memory size
          cmd_list.fillBuffer(stats_buffer.getBuffer(), 0u, sizeof(PPLLResolveStats))
              .bufferMemoryBarrier(stats_buffer.getBuffer(),
                                   gfx::BufferMemoryBarrierType::kTransferToCompute);
        }

        // re-run composite using new pipeline to fill in remaining deeper pixels
        // We only need a memory barrier here since we don't need to read anything
        // back unless printing stats
        cmd_list.pushLabel("Comp fragments 2")
            .dispatchCompute(composite_pipeline,
                             kOverflowComposite,
                             (tile.w + subgroup_size - 1) / subgroup_size,
                             tile.h,
                             1u)
            .popLabel();
        if (is_max_specialization_size || kPrintPPLLStats) {
          // flush commands and wait to retrieve stats
          cmd_list.flush("Comp fragments 2", gfx::CommandList::SubmitType::kWaitComplete);
          // Retrieve the shared memory overflow pixel count
          stats_buffer.getData(&resolve_stats, sizeof(PPLLResolveStats));
          max_sort_array_items =
              std::max(max_sort_array_items, resolve_stats.max_unique_ids);
          max_complex_pixel_count =
              std::max(max_complex_pixel_count, resolve_stats.overflow_pixel_count);
          if constexpr (kPrintPPLLStats) {
            print_stat("  complex pixels: ", resolve_stats.overflow_pixel_count);
          }
        } else {
          cmd_list.imageMemoryBarrier(
              counts_texture, gfx::ImageMemoryBarrierType::kComputeToFragmentShader);
        }
      }
    }
  };

  //
  // Capture and composite batches
  //
  auto const& tile_rects = global_resources_.getTileRects();
  const std::vector<uint32_t>& render_tile_indices =
      using_tiles_ ? tile_indices : image_tile_index;

  for (auto const tile_index : render_tile_indices) {
    CHECK_LE(tile_index, 4U);
    auto const& tile = tile_rects[tile_index];
    cmd_list.setRenderArea(tile.x, tile.y, tile.w, tile.h);

    if (using_batches_) {
      uint32_t batch_offset = 0u;
      for (auto const batch_size : num_primitives_per_batch) {
        CHECK_NE(batch_size, 0U);
        process_batch(draw_callback_, batch_size, batch_offset, tile, tile_index);
        batch_offset += batch_size;
      }
    } else {
      process_batch(draw_callback_, num_primitives_, 0u, tile, tile_index);
      cmd_list.flush("Render batches", gfx::CommandList::SubmitType::kImmediateReturn);
    }
  }

  LOG_IF(WARNING, max_complex_pixel_count > 0u)
      << "Maximum polygon depth complexity exceeded in at least "
      << max_complex_pixel_count << " pixels";

  // restore renderArea to the full image
  cmd_list.setRenderArea(0, 0, render_width_, render_height_);

  //
  // Ensure all commands submitted and wait
  //
  cmd_list.flush("Render batches", gfx::CommandList::SubmitType::kWaitComplete);

  if constexpr (kPrintPPLLStats) {
    stats_stream << "Render and Composite stats:\n";
    print_stat("  using tiles", using_tiles_);
    print_stat("  using batches", using_batches_);
    print_stat("  num batches", using_batches_ ? num_primitives_per_batch.size() : 0u);
    print_stat("  max sort array items", max_sort_array_items);
  }
  VLOG(1) << "PPLL render complete";
}

const PPLLFragmentStats& PPLLRender::getFragmentStats() const {
  return fragment_stats_;
}

}  // namespace gfx
