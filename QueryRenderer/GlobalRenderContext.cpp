#include "GlobalRenderContext.h"

#include "CudaMgr/CudaMgr.h"
#include "DataMgr/DataMgr.h"
#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/DriverInstance.h"
#include "GfxDriver/GfxContext.h"
#include "GfxDriver/Objects/TileBuilder.h"
#include "GfxDriver/Pipeline/Pipeline.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Render/PPLLConstants.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/RenderPass.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "QueryRenderer/Cache/ResultCache.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Renderer.h"
#include "QueryRenderer/Rendering/AccumRenderer.h"
#include "QueryRenderer/Rendering/DistributedCompositor.h"
#include "QueryRenderer/Rendering/MultiGpuCompositor.h"
#include "QueryRenderer/Rendering/QueryRenderSMAAPass.h"
#include "QueryRenderer/Rendering/SeparateMultiSamplesPass.h"
#include "Shared/DeviceGroup.h"
#include "Shared/scope.h"

#ifdef HAVE_CUDA
#include <cuda.h>
#endif  // HAVE_CUDA

namespace QueryRenderer {

using ::gfx::DeviceContext;

std::pair<uint32_t, uint32_t> get_render_target_size_from_render_size(
    uint32_t render_width,
    uint32_t render_height) {
  return {render_width + 1, render_height};
}

GlobalRenderContext::GlobalRenderContext(const gfx::GfxContext& gfx_context,
                                         Data_Namespace::DataMgr* const data_mgr,
                                         CudaMgr_Namespace::CudaMgr* const cuda_mgr,
                                         const size_t render_mem_bytes,
                                         const bool use_last_gpu_for_compositor,
                                         const gfx::RasterSampleCount raster_sample_count,
                                         const ServerRole server_role)
    : gfx_context_{gfx_context}
    , data_mgr_{data_mgr}
    , cuda_mgr_{cuda_mgr}
    , query_result_cache_{std::make_unique<QueryResultCache>()}
    , render_mem_bytes_{render_mem_bytes}
    , use_last_gpu_for_compositor_{use_last_gpu_for_compositor}
    , raster_sample_count_{raster_sample_count}
    , num_samples_{gfx::raster_sample_count_enum_to_value(raster_sample_count)}
    , server_role_{server_role}
    , render_target_width_{0}
    , render_target_height_{0}
    , accum_tx_array_depth_{0} {
  CHECK(query_result_cache_);
}

GlobalRenderContext::~GlobalRenderContext() {
  clearGpuMemory();
}

void GlobalRenderContext::init(const gfx::DriverInstance& gfx_driver) {
  if (areCachesAndResourcesComplete(false)) {
    return;
  }

#ifdef HAVE_CUDA
  auto const& device_group =
      cuda_mgr_ ? cuda_mgr_->getDeviceGroup() : gfx_driver.getDeviceGroup();
  for (auto const& device_info : device_group) {
    gpu_data_map_.insert(
        std::make_unique<RootPerGpuData>(gfx_driver, device_info, cuda_mgr_));
  }
#else
  // for non-cuda builds, only single gpu rendering is currently supported due to the
  // compositor requiring cuda. So, we'll just use the first available gpu.
  // TODO(croot): extend this to use the start_gpu/num_gpus configuration parameters.

  // NOTE: device_group in this context is a vector copy because we're going to modify it.
  auto const& global_device_group =
      cuda_mgr_ ? cuda_mgr_->getDeviceGroup() : gfx_driver.getDeviceGroup();
  CHECK_GT(global_device_group.size(), size_t(0));
  heavyai::DeviceGroup device_group = {global_device_group[0]};

  auto const& primary_device_info = device_group[0];
  LOG(INFO) << "CUDA-disabled servers are forced to use a single gpu for rendering. "
               "Using uuid: "
            << primary_device_info.uuid;

  // scoping so the context guard is cleared after the device context is created
  {
    const auto inserted = gpu_data_map_
                              .insert(std::make_unique<RootPerGpuData>(
                                  gfx_driver, primary_device_info, nullptr))
                              .second;

    CHECK(inserted) << primary_device_info.uuid;
  }
#endif  // HAVE_CUDA

  ScopeGuard completeness_check = [this] {
    if (!areCachesAndResourcesComplete(true)) {
      // Log error and clean up partial initialization. Repeated requests will still fail
      // if memory is already exhausted.
      // TODO(scb) - many things, this is a stop gap
      LOG(ERROR) << "Render resources and caches incomplete, unable to render";
      clearGpuMemory();
    }
  };
  initCachesAndResources(device_group);

#ifdef HAVE_CUDA
  // register CudaMgr callback (should not already be registered)
  if (cuda_mgr_) {
    device_memory_allocation_map_info_.setCBID(
        cuda_mgr_->getDeviceMemoryAllocationMap().registerMapChangedCB(
            [this](auto&&... args) {
              return this->deviceMemoryAllocationMapChangedCB(
                  std::forward<decltype(args)>(args)...);
            }));
  }
#endif
}

void GlobalRenderContext::initCachesAndResources(
    const heavyai::DeviceGroup& device_group) {
  RENDER_LOG_SCOPE();
  auto const& shader_mgr = gfx_context_.getShaderManager();

  // Subgroup size for compute shaders
  auto const& driver = gfx_context_.getPrimaryDriver();
  auto subgroup_size = driver.getLimits().subgroup_size;
  CHECK_GT(subgroup_size, 0u);
  auto subgroup_size_str = std::to_string(subgroup_size);

  // Extents and StdDev compute shader caches
  static constexpr gfx::DeviceCapabilityBits extents_requires =
      gfx::DeviceCapabilityBits::kSubgroupVote |
      gfx::DeviceCapabilityBits::kSubgroupBallot |
      gfx::DeviceCapabilityBits::kSubgroupArithmetic;
  static const constexpr gfx::DeviceCapabilityBits std_dev_requires =
      gfx::DeviceCapabilityBits::kSubgroupVote |
      gfx::DeviceCapabilityBits::kSubgroupArithmetic |
      gfx::DeviceCapabilityBits::kSubgroupExtendedTypes;

  auto accum_extents_builder =
      shader_mgr.createBuilderVector({{"Rendering/accumulatorTx_findExtents.comp"}});
  auto accum_stddev_builder =
      shader_mgr.createBuilderVector({{"Rendering/accumulatorTx_findStdDev.comp"}});

  accum_extents_builder[0]->replaceFirstTag("workgroupSize", subgroup_size_str);
  accum_stddev_builder[0]->replaceFirstTag("workgroupSize", subgroup_size_str);

  bool extents_use_subgroups = driver.queryCapabilities(extents_requires);
  bool stddev_use_subgroups = driver.queryCapabilities(std_dev_requires);

  accum_extents_builder[0]->replaceFirstTag("useSubgroups",
                                            std::to_string(extents_use_subgroups));
  accum_stddev_builder[0]->replaceFirstTag("useSubgroups",
                                           std::to_string(stddev_use_subgroups));

  auto accum_extents_cache =
      shader_mgr.createCacheVector(std::move(accum_extents_builder));
  auto accum_stddev_cache = shader_mgr.createCacheVector(std::move(accum_stddev_builder));
  CHECK(!accum_extents_cache.empty());
  CHECK(!accum_stddev_cache.empty());

  auto accum_id_pass_caches = shader_mgr.createCacheVectorFromTemplate(
      {{"Rendering/fullScreenTriangle.vert"}, {"Rendering/accumulatorIDPass.frag"}});

  auto clear_query_output_buffer_cache = shader_mgr.createCacheVectorFromTemplate(
      {{"Rendering/clearQueryOutputBuffer.comp"}});

  // PPLL shader caches
  gfx::ShaderCacheShPtrVector ppll_stats_cache;
  gfx::ShaderCacheShPtrVector ppll_tile_stats_cache;
  gfx::ShaderCacheShPtrVector ppll_debug_viz_cache;
  auto ppll_stats_builder = shader_mgr.createBuilderVector({{"Marks/ppllStats.comp"}});
  ppll_stats_builder[0]->replaceFirstTag("workgroupSize", subgroup_size_str);
  ppll_stats_builder[0]->setExternalUniformBuffers({"IMAGE_DATA_UBO"});
  ppll_stats_cache = shader_mgr.createCacheVector(std::move(ppll_stats_builder));

  auto ppll_tile_stats_builder =
      shader_mgr.createBuilderVector({{"Marks/ppllStatsTiled.comp"}});
  ppll_tile_stats_builder[0]->replaceFirstTag(
      "numTiles", std::to_string(gfx::kNumPPLLSharedUboTiles));
  ppll_tile_stats_builder[0]->replaceFirstTag("workgroupSize", subgroup_size_str);
  ppll_tile_stats_builder[0]->setExternalUniformBuffers({"IMAGE_TILES_UBO"});
  ppll_tile_stats_cache =
      shader_mgr.createCacheVector(std::move(ppll_tile_stats_builder));

  auto ppll_debug_viz_builder =
      shader_mgr.createBuilderVector({{"Marks/ppllDebugVisualizer.comp"}});
  ppll_debug_viz_builder[0]->replaceFirstTag("numSamples", std::to_string(num_samples_));
  ppll_debug_viz_builder[0]->replaceFirstTag("workgroupSize", subgroup_size_str);
  ppll_debug_viz_builder[0]->setExternalUniformBuffers({"IMAGE_DATA_UBO"});
  ppll_debug_viz_cache = shader_mgr.createCacheVector(std::move(ppll_debug_viz_builder));

  //
  // Build global gpu resources
  //
  // The multi-gpu compositor requires cuda / vulkan interop when rendering with
  // vulkan on multiple gpus. The ms_framebuffer attachments must be backed by
  // exportable memory
  bool require_api_export_for_compositing = (device_group.size() > 1) && (cuda_mgr_);

  for (auto const& device_info : device_group) {
    if (cuda_mgr_) {
      // need to set a cuda context before creating interop buffers
      cuda_mgr_->setContext(device_info.index);
    }

    auto itr = gpu_data_map_.find(device_info.gpu_id);
    CHECK(itr != gpu_data_map_.end());
    auto* gpu_data = itr->get();

    auto const& device_context = gpu_data->getDeviceContext();
    auto& rsrc_mgr = gpu_data->getResourceManager();
    auto& imported_buffer_mgr = gpu_data->getImportedBufferManager();

    // create a multi-sampled framebuffer
    QueryFramebuffer::CreateFlags framebuffer_flags =
        QueryFramebuffer::CreateFlags::kSupportHitTest |
        QueryFramebuffer::CreateFlags::kSupportDepthTest |
        QueryFramebuffer::CreateFlags::kSupportStencil;

    gpu_data->ms_framebuffer_ = std::make_unique<QueryFramebuffer>(
        device_context, "Render MS", raster_sample_count_, framebuffer_flags);

    // create a single-sampled framebuffer
    // this is used for accumulation mark passes (needs depth/stencil)
    // it is also used for anti-aliasing
    // If multi-sampling is enabled, this is used to blit the multi-sampled framebuffers
    // into, otherwise it's used to store the output of an anti-aliasing post-processing
    // pass
    // NOTE: The multi-gpu compositor uses these resources to blit/sample multi-sampled
    // textures
    if (require_api_export_for_compositing) {
      framebuffer_flags |= QueryFramebuffer::CreateFlags::kEnableApiExport;
    }
    framebuffer_flags |= QueryFramebuffer::CreateFlags::kCreateR32UIView;
    gpu_data->aa_framebuffer_ = std::make_unique<QueryFramebuffer>(
        device_context, "Render SS", gfx::RasterSampleCount::k1, framebuffer_flags);

    // create common RenderPasses
    createCommonRenderPasses(*gpu_data);

    // TODO(croot): can make the query result buffer a unique ptr when the embedded data
    // is decoupled from the BaseQueryDataTableVBO class in QueryDataLayout.cpp and the
    // PerGpuData.vbo in that class is made into a pointer or reference.
    gpu_data->query_result_buffer_ =
        (render_mem_bytes_
             ? std::make_shared<QueryVertexBuffer>(imported_buffer_mgr, render_mem_bytes_)
             : nullptr);

    gpu_data->id_pbo_pool_ = std::make_unique<QueryIdMapPboPool>(rsrc_mgr);

    gpu_data->vbo_buffer_pool_ =
        std::make_unique<QueryBufferPool<QueryVertexBuffer>>(imported_buffer_mgr);
    gpu_data->ibo_buffer_pool_ =
        std::make_unique<QueryBufferPool<QueryIndexBuffer>>(imported_buffer_mgr);
    gpu_data->ssbo_buffer_pool_ =
        std::make_unique<QueryBufferPool<QueryShaderStorageBuffer>>(imported_buffer_mgr);
    gpu_data->indibo_buffer_pool_ =
        std::make_unique<QueryBufferPool<QueryIndirectIbo>>(imported_buffer_mgr);
    gpu_data->indvbo_buffer_pool_ =
        std::make_unique<QueryBufferPool<QueryIndirectVbo>>(imported_buffer_mgr);

    // Empty RenderPass and Framebuffer

    // Use a static empty AttachmentManager since it contains no per gpu resources.
    // TODO: This *could* be retrieved from the Framebuffer and modified, which
    // would break a bunch of stuff. Once active attachment juggling is moved into
    // GLRenderPass we should be able to remove the Framebuffer getter, making
    // it safer
    static gfx::AttachmentManager empty_attachment_mgr;
    gpu_data->empty_renderpass_ =
        rsrc_mgr.createRenderPass("Empty", empty_attachment_mgr.getLayout());
    // Create empty Framebuffer as 1x1 (0 size is not legal). It will be resized in
    // prepareRenderTargets
    gpu_data->empty_framebuffer_ = rsrc_mgr.createFramebuffer(
        "Empty", *gpu_data->empty_renderpass_, empty_attachment_mgr, 1, 1, 1);

    // Build resources for accumulation ID pass
    gpu_data->accum_id_pass_resources_ = std::make_unique<AccumIdPassResources>();
    auto& id_resources = *gpu_data->accum_id_pass_resources_;
    gfx::SubpassDescriptor subpass_desc;
    subpass_desc.attachments = {gfx::Framebuffer::Attachment::kColor1,
                                gfx::Framebuffer::Attachment::kColor2,
                                gfx::Framebuffer::Attachment::kColor3};
    id_resources.renderpass =
        rsrc_mgr.createRenderPass("MultiGpuCompositor_ID_Only",
                                  gpu_data->ms_framebuffer_->getFramebufferLayout(),
                                  gfx::RenderPass::ClearBits::kNone,
                                  gfx::ImageLayout::kAttachment,
                                  gfx::ImageLayout::kAttachment,
                                  {subpass_desc});
    id_resources.material =
        rsrc_mgr.createMaterial("Accum ID Pass", accum_id_pass_caches);
    id_resources.pipeline_desc = std::make_unique<gfx::PipelineDescriptor>();
    id_resources.pipeline_desc->setRasterSampleCount(raster_sample_count_);
    id_resources.pipeline = rsrc_mgr.createGraphicsPipeline(
        "Accum ID Pass", *id_resources.material, *id_resources.pipeline_desc);
    id_resources.pipeline->create(*id_resources.renderpass);

    // accum extents
    gpu_data->accum_extents_pipelines_ = std::make_unique<AccumExtentsPipelines>();
    {
      auto& pipelines = *gpu_data->accum_extents_pipelines_;

      // create materials
      pipelines.extents_material =
          rsrc_mgr.createMaterial("Accum Extents", accum_extents_cache);
      pipelines.std_dev_material =
          rsrc_mgr.createMaterial("Accum StdDev", accum_stddev_cache);

      // create pipelines
      pipelines.extents_pipeline =
          rsrc_mgr.createComputePipeline("Accum Extents", *pipelines.extents_material);
      pipelines.extents_pipeline->create();

      pipelines.std_dev_pipeline =
          rsrc_mgr.createComputePipeline("Accum StdDev", *pipelines.std_dev_material);
      pipelines.std_dev_pipeline->create();
    }

    // create accum extents buffer
    gpu_data->accum_extents_buffer_ = rsrc_mgr.createBuffer(
        "Accum Extents",
        {gfx::BufferType::kShaderStorageBuffer, sizeof(AccumRenderer::Extents)});

    // clear query output buffer
    gpu_data->clear_query_output_buffer_resources_ =
        std::make_unique<ClearQueryOutputBufferResources>();
    gpu_data->clear_query_output_buffer_resources_->material = rsrc_mgr.createMaterial(
        "Clear Query Output Buffer", clear_query_output_buffer_cache);
    gpu_data->clear_query_output_buffer_resources_->pipeline =
        rsrc_mgr.createComputePipeline(
            "Clear Query Output Buffer",
            *gpu_data->clear_query_output_buffer_resources_->material);
    gpu_data->clear_query_output_buffer_resources_->pipeline->create();

    // Stats pipeline
    gfx::PPLLResources::PipelineResources stats_resources;
    stats_resources.material =
        rsrc_mgr.createMaterial("PPLL Fragment Stats", ppll_stats_cache);
    stats_resources.pipeline =
        rsrc_mgr.createComputePipeline("PPLL Fragment Stats", *stats_resources.material);
    stats_resources.pipeline->create();

    // Tile stats pipeline
    gfx::PPLLResources::PipelineResources tile_stats_resources;
    tile_stats_resources.material =
        rsrc_mgr.createMaterial("PPLL Fragment Tile Stats", ppll_tile_stats_cache);
    tile_stats_resources.pipeline = rsrc_mgr.createComputePipeline(
        "PPLL Fragment Tile Stats",
        *tile_stats_resources.material,
        {},
        {gfx::PushConstantRange(gfx::ShaderStageBits::kCompute, 0u, sizeof(uint32_t))});
    tile_stats_resources.pipeline->create();

    // Debug viz pipeline
    gfx::PPLLResources::PipelineResources debug_vis_resources;
    debug_vis_resources.material =
        rsrc_mgr.createMaterial("PPLL Debug Viz", ppll_debug_viz_cache);
    debug_vis_resources.pipeline =
        rsrc_mgr.createComputePipeline("PPLL Debug Viz", *debug_vis_resources.material);
    debug_vis_resources.pipeline->create();

    // PPLL resources
    gpu_data->ppll_resources_ =
        std::make_unique<gfx::PPLLResources>(device_context,
                                             std::move(stats_resources),
                                             std::move(tile_stats_resources),
                                             std::move(debug_vis_resources));

    // slab address table
    gpu_data->slab_address_table_ =
        std::make_unique<SlabAddressTable>(device_context.getResourceManager());
  }

  // Renderer and support components
  renderer_ = std::make_unique<Renderer>(*this);
  smaa_pass_ = std::make_unique<QueryRenderSMAAPass>(
      *this,
      QueryRenderSMAAPass::SMAAQualityPreset::kHigh,
      QueryRenderSMAAPass::SMAAEdgeDetectionType::kLuma);

  if (raster_sample_count_ != gfx::RasterSampleCount::k1) {
    separate_multisamples_pass_ = std::make_unique<SeparateMultiSamplesPass>(
        *this, require_api_export_for_compositing);
  }

  // Initialize the multi-gpu compositor
  if (cuda_mgr_ && device_group.size() > 1u) {
    multi_gpu_compositor_ = std::make_unique<MultiGpuCompositor>(
        *this, cuda_mgr_, use_last_gpu_for_compositor_);
  }

  // make an accum renderer
  accum_renderer_ = std::make_unique<AccumRenderer>(*this);
}

bool GlobalRenderContext::areCachesAndResourcesComplete(const bool log_incomplete) const {
  // TODO(scb): Consider pushing this down into RootPerGpuData as an isComplete()
  // function. Leaving here for now since the GlobalRenderContext is doing the creation
  // of required bits (it has the knowledge of what completeness means)

  if (gpu_data_map_.empty()) {
    return false;
  } else {
    for (auto const& data : gpu_data_map_) {
      auto const gpu_id = data->getGpuId();
      auto complete = [gpu_id, log_incomplete](const auto& ptr,
                                               const std::string& name) -> bool {
        auto const is_complete = (ptr != nullptr);
        LOG_IF(ERROR, log_incomplete && !is_complete)
            << "GPU " << gpu_id << " has incomplete " << name;
        return is_complete;
      };
      bool res = true;
      // check all components of RootPerGpuData except for the following
      // which are null until first accum render
      //   accum_tx_array_
      //   accum_id_pass_resources_->framebuffer
      res = res && complete(data->ms_framebuffer_, "MS Framebuffer");
      res = res && complete(data->aa_framebuffer_, "AA Framebuffer");
      res = res && complete(data->id_pbo_pool_, "ID PBO Pool");
      res = res && complete(data->empty_renderpass_, "Empty RenderPass");
      res = res && complete(data->empty_framebuffer_, "Empty Framebuffer");
      for (auto const& crp : data->common_render_passes_) {
        auto crp_name = crp ? crp->getTrackingData().origin : "";
        res = res && complete(crp, "Common Render Pass " + crp_name);
      }
      res = res && complete(data->vbo_buffer_pool_, "VBO Pool");
      res = res && complete(data->ibo_buffer_pool_, "IBO Pool");
      res = res && complete(data->ssbo_buffer_pool_, "SSBO Pool");
      res = res && complete(data->indibo_buffer_pool_, "IndIBO Pool");
      res = res && complete(data->indvbo_buffer_pool_, "IndVBO Pool");
      res = res && complete(data->accum_extents_buffer_, "Accum Ext Buffer");
      res = res && complete(data->accum_extents_pipelines_, "Accum Ext Pipelines");
      res = res && complete(data->accum_extents_pipelines_->extents_material,
                            "Accum Ext Pipelines Extents Material");
      res = res && complete(data->accum_extents_pipelines_->std_dev_material,
                            "Accum Ext Pipelines Std Dev Material");
      res = res && complete(data->accum_extents_pipelines_->extents_pipeline,
                            "Accum Ext Pipelines Extents Pipeline");
      res = res && complete(data->accum_extents_pipelines_->std_dev_pipeline,
                            "Accum Ext Pipelines Std Dev Pipeline");
      res = res && complete(data->accum_id_pass_resources_, "Accum ID Pass Resources");
      res = res &&
            complete(data->accum_id_pass_resources_->material, "Accum ID Pass Material");
      res = res && complete(data->accum_id_pass_resources_->pipeline_desc,
                            "Accum ID Pass PipelineDesc");
      res = res &&
            complete(data->accum_id_pass_resources_->pipeline, "Accum ID Pass Pipeline");
      res = res && complete(data->accum_id_pass_resources_->renderpass,
                            "Accum ID Pass RenderPass");
      if (!res) {
        return false;
      }
    }
  }
  return true;
}

void GlobalRenderContext::prepareRenderTargets(const QueryRendererContext& render_context,
                                               const std::set<GpuId>& used_gpus) {
  // Fix for [BE-3904] Right column of pixels incorrect with tight fitting framebuffers
  // This guarantees we have a 1 pixel pad on the right edge. Bottom edges don't seem
  // to be impacted.

  // TODO: profile this so we understand the time versus memory tradeoff when going from
  // 1 to many to 1 gpu configurations.
  // TODO: maybe destroy any render targets we don't need anymore base on above
  // information
  RENDER_LOG_SCOPE_P(used_gpus);

  auto [required_width, required_height] = get_render_target_size_from_render_size(
      render_context.getWidth(), render_context.getHeight());
  auto width_to_use = std::max(render_target_width_, required_width);
  auto height_to_use = std::max(render_target_height_, required_height);
  if ((width_to_use != render_target_width_) ||
      (height_to_use != render_target_height_)) {
    RENDER_LOG() << "render target size [" << width_to_use << "x" << height_to_use << "]";
    // Ensure any resource caches are cleared before resizing render target resources
    if (multi_gpu_compositor_) {
      multi_gpu_compositor_->purgeResourceCache();
    }

    // Prepare framebuffer resources for all gpus
    for (auto& gpu_data : gpu_data_map_) {
      gpu_data->prepareRenderTargets(width_to_use, height_to_use);
    }

    // Update antialiasing passes
    smaa_pass_->prepareRenderTargets(width_to_use, height_to_use);
    if (separate_multisamples_pass_ != nullptr) {
      separate_multisamples_pass_->prepareRenderTargets(width_to_use, height_to_use);
    }
  }

  // prepare PPLL resources
  if (render_context.usesPerPixelLinkedLists()) {
    for (auto& gpu_data : gpu_data_map_) {
      gpu_data->ppll_resources_->setExternalCountsTexture(
          *gpu_data->aa_framebuffer_->getTexture(QueryRenderer::FboAttachment::Color),
          QueryFramebuffer::kR32UIViewId);
      // PPLL targets must be sized to the true render size, not the padded size
      // required for multi-sampled framebuffer attachments
      gpu_data->ppll_resources_->prepareRenderTargets(render_context.getWidth(),
                                                      render_context.getHeight());
    }
  } else {
    for (auto& gpu_data : gpu_data_map_) {
      gpu_data->ppll_resources_->destroyDynamicBuffersAndImages();
    }
  }

  // prepare/destroy accum texture array
  auto required_accum_depth = render_context.getNumRequiredAccumulatorTextures();
  auto accum_tx_array_depth_to_use =
      std::max(accum_tx_array_depth_, required_accum_depth);
  if (accum_tx_array_depth_to_use > 0u) {
    if ((width_to_use > render_target_width_) ||
        (height_to_use > render_target_height_) ||
        (accum_tx_array_depth_to_use > accum_tx_array_depth_)) {
      RENDER_LOG() << "preparing accum tx array [" << width_to_use << "x" << height_to_use
                   << "x" << accum_tx_array_depth_to_use << "]";
      for (auto& gpu_data : gpu_data_map_) {
        gpu_data->prepareAccumTextureArray(
            width_to_use, height_to_use, accum_tx_array_depth_to_use);
        gpu_data->updateAccumIDPassResources();
      }
    }
  } else {
    for (auto& gpu_data : gpu_data_map_) {
      gpu_data->destroyAccumTextureArray();
    }
  }

  // the new sizes, whether we resized anything or not
  render_target_width_ = width_to_use;
  render_target_height_ = height_to_use;
  accum_tx_array_depth_ = accum_tx_array_depth_to_use;

  // Update the multi-gpu and distributed compositors
  if (multi_gpu_compositor_) {
    multi_gpu_compositor_->prepareRenderTargets(
        render_target_width_, render_target_height_, render_context, used_gpus);
  }
  if (distributed_compositor_) {
    distributed_compositor_->prepareRenderTargets(render_target_width_,
                                                  render_target_height_);
  }

  // update descriptors / bindings
  if (separate_multisamples_pass_ != nullptr) {
    separate_multisamples_pass_->postPrepareRenderTargets();
  }
  smaa_pass_->postPrepareRenderTargets();
}

void GlobalRenderContext::createCommonRenderPasses(RootPerGpuData& gpu_data) {
  auto& rsrc_mgr = gpu_data.getDeviceContext().getResourceManager();
  auto const& ms_layout = gpu_data.ms_framebuffer_->getFramebufferLayout();
  auto const& ss_layout = gpu_data.aa_framebuffer_->getFramebufferLayout();

  static constexpr int kAllAttachmentsClear =
      static_cast<int>(CommonRenderPassType::kAllAttachmentsClear);
  static constexpr int kAllAttachments =
      static_cast<int>(CommonRenderPassType::kAllAttachments);
  static constexpr int kDepthStencilThenAll =
      static_cast<int>(CommonRenderPassType::kDepthStencilThenAll);
  static constexpr int kCount = static_cast<int>(CommonRenderPassType::kCount);

  // Build common renderpasses
  // the triples are identical apart from AllAttachmentsClear where we set
  // the final layout for the SS variant to be ShaderReadOnly
  auto create_common_render_passes = [&](const gfx::Framebuffer::Layout& layout,
                                         const gfx::ImageLayout all_clear_final_layout,
                                         const std::string& suffix,
                                         int offset) {
    gpu_data.common_render_passes_[kAllAttachmentsClear + offset] =
        rsrc_mgr.createRenderPass("Common all attachments (cleared) " + suffix,
                                  layout,
                                  gfx::RenderPass::ClearBits::kAll,
                                  gfx::ImageLayout::kUndefined,
                                  all_clear_final_layout);

    gpu_data.common_render_passes_[kAllAttachments + offset] =
        rsrc_mgr.createRenderPass("Common all attachments " + suffix, layout);

    std::vector<gfx::SubpassDescriptor> subpasses(2);
    subpasses[0] = {{gfx::Framebuffer::Attachment::kDepthStencil}, {}};
    subpasses[1] = {{ms_layout.getAttachmentBindingSet()}, {}};
    gpu_data.common_render_passes_[kDepthStencilThenAll + offset] =
        rsrc_mgr.createRenderPass("Common depthstencil then all " + suffix,
                                  layout,
                                  gfx::RenderPass::ClearBits::kStencil,
                                  gfx::ImageLayout::kAttachment,
                                  gfx::ImageLayout::kAttachment,
                                  subpasses);
  };

  create_common_render_passes(ms_layout, gfx::ImageLayout::kAttachment, "(MS)", 0);
  create_common_render_passes(
      ss_layout, gfx::ImageLayout::kShaderReadOnly, "(SS)", kCount);

  // Build accum renderpasses
  // 0 = "2ndPass" only, no extents
  std::vector<gfx::SubpassDescriptor> subpasses(1);
  subpasses[0].attachments = {gfx::Framebuffer::Attachment::kColor0};
  subpasses[0].dependencies = gfx::SubpassDependencyBits::kFragmentShaderRead;

  gpu_data.accum_render_pass_ =
      rsrc_mgr.createRenderPass("Accum",
                                ms_layout,
                                gfx::RenderPass::ClearBits::kNone,
                                gfx::ImageLayout::kAttachment,
                                gfx::ImageLayout::kAttachment,
                                subpasses);
}

void GlobalRenderContext::resetRenderTargetSize() {
  RENDER_LOG_SCOPE();
  render_target_width_ = 0u;
  render_target_height_ = 0u;
  accum_tx_array_depth_ = 0u;
}

void GlobalRenderContext::clearGpuMemory() {
  RENDER_LOG_SCOPE();
  // to force proper teardown, we need to clear out the distributed compositor first
  distributed_compositor_ = nullptr;
  for (auto& gpu_data : gpu_data_map_) {
    gpu_data->clearResources();
  }
  multi_gpu_compositor_ = nullptr;
  renderer_ = nullptr;
  accum_renderer_ = nullptr;
  smaa_pass_ = nullptr;
  separate_multisamples_pass_ = nullptr;
  gpu_data_map_.clear();
  render_target_width_ = 0u;
  render_target_height_ = 0u;
  accum_tx_array_depth_ = 0u;

  // Clear hit-test cache
  query_result_cache_->clear();

#ifdef HAVE_CUDA
  // unregister CudaMgr callback if needed?
  auto const cbid = device_memory_allocation_map_info_.clearCBID();
  if (cuda_mgr_ && cbid) {
    cuda_mgr_->getDeviceMemoryAllocationMap().unregisterMapChangedCB(cbid);
  }
#endif
}

void GlobalRenderContext::clearCpuMemory() {
  query_result_cache_->clear();
}

GpuId GlobalRenderContext::getStartGpuId() const {
  const RootPerGpuDataMap_in_order& in_order = gpu_data_map_.get<inorder>();
  CHECK(in_order.size());
  return in_order[0]->getGpuId();
}

GpuId GlobalRenderContext::getLastGpuId() const {
  const RootPerGpuDataMap_in_order& in_order = gpu_data_map_.get<inorder>();
  CHECK(in_order.size());
  return in_order.back()->getGpuId();
}

RootPerGpuData& GlobalRenderContext::getGpuData(GpuId gpu_id) const {
  auto itr = gpu_data_map_.find(gpu_id);
  CHECK(itr != gpu_data_map_.end());
  return *(itr->get());
}

GpuId GlobalRenderContext::getGpuId(size_t gpu_index) const {
  const auto& in_order = gpu_data_map_.get<inorder>();
  RUNTIME_EX_ASSERT(gpu_index < in_order.size(),
                    "GlobalRenderContext::getGpuId(): Invalid gpu index " +
                        std::to_string(gpu_index) + ". There are only " +
                        std::to_string(in_order.size()) + " gpus available.");
  return in_order[gpu_index]->getGpuId();
}

RootPerGpuData& GlobalRenderContext::getGpuDataFromIndex(size_t gpu_index) const {
  const auto& in_order = gpu_data_map_.get<inorder>();
  RUNTIME_EX_ASSERT(gpu_index < in_order.size(),
                    "GlobalRenderContext::getGpuId(): Invalid gpu index " +
                        std::to_string(gpu_index) + ". There are only " +
                        std::to_string(in_order.size()) + " gpus available.");
  return *in_order[gpu_index];
}

// TODO(scb): A node is either the aggregator or a leaf, but we treat this state as
// if it was configurable per render session. We need to move the aggregator flag
// checks out of QueryRendererContext and into global configuration state.
DistributedCompositor* GlobalRenderContext::getDistributedCompositor(
    const QueryRendererContext& ctx) {
  RUNTIME_EX_ASSERT(
      gpu_data_map_.size(),
      "Cannot get a distributed render compositor. There are no devices initialized.");

  if (!distributed_compositor_ && ctx.isAggregatorRender()) {
    auto gpu_id_to_use = multi_gpu_compositor_ ? getCompositorGpuId() : getStartGpuId();
    auto* fbo = getGpuData(gpu_id_to_use).getRenderFramebuffer();
    CHECK(fbo);
    distributed_compositor_ = std::make_unique<DistributedCompositor>(*this, *fbo);
    CHECK(distributed_compositor_);
  }
  return distributed_compositor_.get();
}

GpuId GlobalRenderContext::getCompositorGpuId() const {
  RUNTIME_EX_ASSERT(multi_gpu_compositor_ != nullptr,
                    "Cannot get the compositor gpu id. The compositor is uninitialized.");

  return multi_gpu_compositor_->getDeviceContext().getGpuId();
}

const gfx::GfxContext& GlobalRenderContext::getGfxContext() const {
  return gfx_context_;
}

const Renderer& GlobalRenderContext::getRenderer() const {
  return *renderer_;
}

Data_Namespace::DataMgr* GlobalRenderContext::getDataMgr() {
  return data_mgr_;
}

const CudaMgr_Namespace::CudaMgr* GlobalRenderContext::getCudaMgr() const {
  return cuda_mgr_;
}

gfx::DriverType GlobalRenderContext::getDriverType() const {
  return gfx_context_.getPrimaryDriver().getType();
}

void GlobalRenderContext::logMemorySummary(std::ostream& os) const {
  os << "========================\n";
  os << "Renderer memory summary\n\n";
  for (auto const& gpu_data : gpu_data_map_) {
    if (gpu_data.get() != gpu_data_map_.begin()->get()) {
      os << "\n------\n\n";
    }
    gpu_data->device_ctx_->getResourceManager().logMemorySummary(os);
  }
  os << "========================\n";
}

bool GlobalRenderContext::alwaysGenerateBoundsForPolyRendering() const {
  return false;  // flip this
}

bool GlobalRenderContext::generateTotalTrianglesForPPLL() const {
  return false;  // flip this
}

#ifdef HAVE_CUDA
void GlobalRenderContext::deviceMemoryAllocationMapChangedCB(const int gpu_id) {
  // called from CudaMgr
  // set flag under lock
  device_memory_allocation_map_info_.setChanged(gpu_id);
}
#endif

void GlobalRenderContext::updateSlabAddressTableAndBuffers(const int gpu_id) {
#ifdef HAVE_CUDA
  // check and clear flag under lock
  bool changed = device_memory_allocation_map_info_.clearChanged(gpu_id);

  // anything to do?
  if (changed) {
    // get GPU Data for this ID
    auto itr = gpu_data_map_.find(gpu_id);
    CHECK(itr != gpu_data_map_.end());
    auto* gpu_data = itr->get();
    CHECK(gpu_data);
    CHECK(gpu_data->slab_address_table_);

    // get all the allocations (all GPUs)
    auto const device_memory_allocation_map =
        cuda_mgr_->getDeviceMemoryAllocationMap().getMap();

    // prepare to (re)build table
    gpu_data->slab_address_table_->reset();

    // iterate all the allocations
    for (auto const& [cuda_addr, allocation] : device_memory_allocation_map) {
      // only consider slab allocations on this GPU
      if (allocation.device_uuid == gpu_data->getDeviceContext().getGpuUUID() &&
          allocation.is_slab) {
        // export this allocation
        int exported_fd = cuda_mgr_->exportHandle(allocation.handle);
        CHECK(exported_fd);

        // add to table
        gpu_data->slab_address_table_->addEntry(cuda_addr, allocation.size, exported_fd);
      }
    }

    // finalize the table and update the shared uniform buffer
    gpu_data->slab_address_table_->finalizeAndUpdateBuffer();
  }
#endif
}

#ifdef HAVE_CUDA
void DeviceMemoryAllocationMapInfo::setCBID(const uint32_t cbid) {
  CHECK_EQ(map_changed_cbid_, 0u);
  map_changed_cbid_ = cbid;
}
const uint32_t DeviceMemoryAllocationMapInfo::clearCBID() {
  const uint32_t cbid = map_changed_cbid_;
  map_changed_cbid_ = 0u;
  return cbid;
}

void DeviceMemoryAllocationMapInfo::setChanged(const int gpu_id) {
  std::lock_guard<std::mutex> map_lock(map_changed_flags_mutex_);
  CHECK_LT(gpu_id, kMaxGPUs);
  map_changed_flags_[gpu_id] = true;
}

bool DeviceMemoryAllocationMapInfo::clearChanged(const int gpu_id) {
  std::lock_guard<std::mutex> map_lock(map_changed_flags_mutex_);
  CHECK_LT(gpu_id, kMaxGPUs);
  bool was_changed = map_changed_flags_[gpu_id];
  map_changed_flags_[gpu_id] = false;
  return was_changed;
}
#endif

}  // namespace QueryRenderer
