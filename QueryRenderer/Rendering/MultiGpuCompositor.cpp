#include "QueryRenderer/Rendering/MultiGpuCompositor.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/RenderPass.h"
#include "GfxDriver/Resources/Texture.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "Logger/Logger.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Renderer.h"
#include "QueryRenderer/Rendering/AccumRenderer.h"
#include "QueryRenderer/Rendering/QueryFramebuffer.h"
#include "QueryRenderer/Rendering/SeparateMultiSamplesPass.h"
#include "QueryRenderer/ResourceTracking.h"
#include "QueryRenderer/Scales/ScaleAccumRenderState.h"
#include "QueryRenderer/Scales/ScaleAccumState.h"
#include "Shared/scope.h"

#define PROFILE_GPU_CALLBACK false
#if PROFILE_GPU_CALLBACK
#include <iostream>
#include "Shared/measure.h"
#endif

using ::gfx::ImageUsageBits;
using ::gfx::PixelFormat;
using ::gfx::SamplerFilterMode;
using ::gfx::SamplerWrapMode;

namespace QueryRenderer {

MultiGpuCompositor::MultiGpuCompositor(const GlobalRenderContext& global_context,
                                       const CudaMgr_Namespace::CudaMgr* cuda_mgr,
                                       const bool use_last_gpu)
    : global_context_{global_context}
    , cuda_mgr_{cuda_mgr}
    , comp_device_ctx_{global_context
                           .getGpuData(use_last_gpu ? global_context.getLastGpuId()
                                                    : global_context.getStartGpuId())
                           .getDeviceContext()}
    , start_gpu_id_{global_context.getStartGpuId()}
    , num_samples_{global_context_.getNumSamples()}
    , used_texture_array_bitmap_{0u}
    , are_resources_complete_{false}
    , is_accum_texture_dirty_{true}
    , render_target_width_{0}
    , render_target_height_{0}
    , id_only_pass_framebuffer_{nullptr} {
  CHECK(cuda_mgr) << "cuda is currently required for egl compositing";
  LOG(INFO) << "Multi-GPU compositor using GPU " << comp_device_ctx_.getGpuId();
  RENDER_LOG() << "Using gpu " << comp_device_ctx_.getGpuId()
               << " for multi-gpu compositing";

  // Create the internal compositing framebuffer
  // Depth is enabled to allow it to work interchangably with the msFramebuffer
  // when calling AccumRenderer::render. Once all renders flow through the compositor
  // it should be possible to disable it
  framebuffer_ = std::make_unique<QueryFramebuffer>(
      comp_device_ctx_, "MultiGpuCompositor", true, true, true, num_samples_, false);

  initRenderPasses();
  initMaterialResources();
  initPipelines();
}

MultiGpuCompositor::~MultiGpuCompositor() {
  // Transfer contexts must be destroyed before destroying the texture arrays
  // to ensure cuda graphics resources are disconnected first
  destroyPipelines();
  destroyRenderPasses();
  purgeResourceCache();
}

const gfx::DeviceContext& MultiGpuCompositor::getDeviceContext() const {
  return comp_device_ctx_;
}

QueryFramebuffer& MultiGpuCompositor::getFramebuffer() {
  CHECK(framebuffer_);
  return *framebuffer_;
}

void MultiGpuCompositor::destroyBaseTextureArrays() {
  gpu_id_to_texture_array_index_map_.clear();
  gfx::DeviceContext::ContextGuard ctx_guard(&comp_device_ctx_);

  auto& resource_mgr = comp_device_ctx_.getResourceManager();

  for (auto& rgba_texture_array : rgba_texture_arrays_) {
    resource_mgr.destroyTexture(std::move(rgba_texture_array));
  }
  rgba_texture_arrays_.resize(0);

  for (auto& tex : id_texture_arrays_) {
    if (tex) {
      resource_mgr.destroyTexture(std::move(tex));
    }
  }
}

void MultiGpuCompositor::destroyAccumTextureArrays() {
  gfx::DeviceContext::ContextGuard ctx_guard(&comp_device_ctx_);

  auto& resource_mgr = comp_device_ctx_.getResourceManager();

  if (accumulation_texture_array_) {
    resource_mgr.destroyTexture(std::move(accumulation_texture_array_));
  }
  if (accumulation_copy_texture_) {
    resource_mgr.destroyTexture(std::move(accumulation_copy_texture_));
  }
}

void MultiGpuCompositor::initRenderPasses() {
  auto& resource_mgr = comp_device_ctx_.getResourceManager();
  auto const& layout = framebuffer_->getFramebufferLayout();

  render_pass_ = resource_mgr.createRenderPass("MultiGpuCompositor_All", layout);

  render_pass_clear_ = resource_mgr.createRenderPass("MultiGpuCompositor_All_Clear",
                                                     layout,
                                                     gfx::RenderPass::ClearBits::kAll,
                                                     gfx::ImageLayout::kUndefined);

  gfx::SubpassDescriptor subpass_desc;
  subpass_desc.attachments = {gfx::Framebuffer::Attachment::kColor1,
                              gfx::Framebuffer::Attachment::kColor2,
                              gfx::Framebuffer::Attachment::kColor3};
  render_pass_id_ = resource_mgr.createRenderPass("MultiGpuCompositor_ID_Only",
                                                  layout,
                                                  gfx::RenderPass::ClearBits::kNone,
                                                  gfx::ImageLayout::kAttachment,
                                                  gfx::ImageLayout::kAttachment,
                                                  {subpass_desc});

  // In single node, mark Color0 will already contain accumulation color information and
  // be in kAttachment, so its layout must be preserved (transition from kUndefined will
  // trash contents). In distributed mode the accumulation color pass is skipped by
  // compositePass, so transition all the attachments to kAttachment which is what the
  // DistributedCompositor expects. We still only need IDs to be cleared so the
  // SubpassDescriptor attachment set can still exclude Color0
  gfx::AttachmentToImageLayoutMap unused_attachment_layouts;
  if (global_context_.getServerRole() != ServerRole::kLeaf) {
    unused_attachment_layouts[gfx::Framebuffer::Attachment::kColor0] =
        gfx::ImageLayout::kAttachment;
  }
  render_pass_id_clear_ =
      resource_mgr.createRenderPass("MultiGpuCompositor_ID_Only_Clear",
                                    layout,
                                    gfx::RenderPass::ClearBits::kAll,
                                    gfx::ImageLayout::kUndefined,
                                    gfx::ImageLayout::kAttachment,
                                    {subpass_desc},
                                    unused_attachment_layouts);
}

void MultiGpuCompositor::destroyRenderPasses() {
  auto& resource_mgr = comp_device_ctx_.getResourceManager();
  if (render_pass_) {
    resource_mgr.destroyRenderPass(std::move(render_pass_));
  }
  if (render_pass_clear_) {
    resource_mgr.destroyRenderPass(std::move(render_pass_clear_));
  }
  if (render_pass_id_) {
    resource_mgr.destroyRenderPass(std::move(render_pass_id_));
  }
  if (render_pass_id_clear_) {
    resource_mgr.destroyRenderPass(std::move(render_pass_id_clear_));
  }
}

void MultiGpuCompositor::prepareRenderTargets(uint32_t width,
                                              uint32_t height,
                                              const QueryRendererContext& render_context,
                                              const std::set<GpuId>& used_gpus) {
  RENDER_LOG_SCOPE_P(used_gpus);

  // If caches are incomplete, call purge to ensure there is no
  // partial state remaining from an exception
  if (!are_resources_complete_) {
    purgeResourceCache();
  } else {
    are_resources_complete_ = false;
  }

  // check if all used_gpus have been registered
  bool did_used_gpus_change = false;
  for (auto id : used_gpus) {
    if (registered_gpus_.find(id) == registered_gpus_.end()) {
      did_used_gpus_change = true;
      break;
    }
  }

  // Check for render target size change
  bool did_render_target_size_change =
      (render_target_width_ != width) || (render_target_height_ != height);

  // Purge everything for major structural changes
  if (did_used_gpus_change || did_render_target_size_change) {
    RENDER_LOG() << "rebuilding render targets";
    purgeResourceCache();

    registered_gpus_ = used_gpus;
    auto num_gpus = registered_gpus_.size();

    render_target_width_ = width;
    render_target_height_ = height;

    if (num_gpus > 1) {
      createBaseTextureArrays(num_gpus);
      framebuffer_->resize(width, height);
      id_only_pass_framebuffer_ =
          framebuffer_->getOrCreateFramebufferForRenderPass(*render_pass_id_);
    }
  }

  // Check if the required number accumulation textures has changed
  auto current_num_accum_textures =
      accumulation_texture_array_ ? accumulation_texture_array_->getDepth() : 0ULL;
  auto required_num_accum_textures = render_context.getNumRequiredAccumulatorTextures();

  // Prepare for accumulation
  auto num_gpus = registered_gpus_.size();
  if ((num_gpus > 1) && (required_num_accum_textures != current_num_accum_textures)) {
    // ensure any current resources are destroyed
    gl_accum_transfer_ctx_ = nullptr;
    destroyAccumTextureArrays();
    createAccumTextureArrays(required_num_accum_textures);
  }

  // init transfer context and fill bitmap
  if (num_gpus > 1) {
    initTransferContexts(render_context);
    // tiling is Vulkan only
    if (transfer_ctx_) {
      // Adjust tiling to match the current render size to better optimize
      // tiles given the current tile buffer size
      transfer_ctx_->updateTileQueue(render_context.getWidth(),
                                     render_context.getHeight());
    }

    used_texture_array_bitmap_ = 0u;
    for (auto id : used_gpus) {
      used_texture_array_bitmap_ =
          used_texture_array_bitmap_ | (1u << gpu_id_to_texture_array_index_map_[id]);
    }

    initMaterialResourceBindingCaches();
  }

  are_resources_complete_ = true;
}

void MultiGpuCompositor::purgeResourceCache() {
  registered_gpus_.clear();
  // destroy transfer contexts prior to destroying texture arrays
  // so cuda resources are disconnected
  transfer_ctx_ = nullptr;

  gl_rgba_transfer_ctx_ = nullptr;
  gl_id_transfer_ctx_ = nullptr;
  gl_accum_transfer_ctx_ = nullptr;

  destroyBaseTextureArrays();
  destroyAccumTextureArrays();
}

static constexpr std::array<FboAttachment, 3> id_attachment_types = {FboAttachment::ID1A,
                                                                     FboAttachment::ID1B,
                                                                     FboAttachment::ID2};
void MultiGpuCompositor::initTransferContexts(
    const QueryRendererContext& render_context) {
  if (global_context_.getDriverType() == gfx::DriverType::kVulkan) {
    //
    // Vulkan singleton context
    //
    if (!transfer_ctx_) {
      transfer_ctx_ = TextureTransferContext::create(
          global_context_, cuda_mgr_, comp_device_ctx_, "Vulkan");
      uint32_t texture_array_index = 0;
      std::vector<const gfx::Texture*> src_textures(id_attachment_types.size());
      for (auto gpu_id : registered_gpus_) {
        gpu_id_to_texture_array_index_map_[gpu_id] = texture_array_index;

        auto const& gpu_data = global_context_.getGpuData(gpu_id);
        auto* src_framebuffer = gpu_data.getAntiAliasingFramebuffer();
        for (size_t i = 0; i < id_attachment_types.size(); ++i) {
          src_textures[i] = src_framebuffer->getTexture(id_attachment_types[i]);
        }

        transfer_ctx_->registerSourceDevice(gpu_data, src_textures, texture_array_index);
        texture_array_index++;
      }
      transfer_ctx_->buildResources(render_target_width_, render_target_height_);
    }
  } else {
    //
    // OpenGL triplet of contexts
    //
    bool init_rgba_context = gl_rgba_transfer_ctx_ == nullptr;
    bool init_id_context = render_context.doHitTest() && (gl_id_transfer_ctx_ == nullptr);
    bool init_accum_context = (render_context.getNumRequiredAccumulatorTextures() > 0) &&
                              gl_accum_transfer_ctx_ == nullptr;

    // Set destination texture arrays
    if (init_rgba_context) {
      gl_rgba_transfer_ctx_ = TextureTransferContext::create(
          global_context_, cuda_mgr_, comp_device_ctx_, "RGBA");
      std::vector<gfx::Texture*> dest_texture_arrays(num_samples_);
      for (size_t i = 0; i < dest_texture_arrays.size(); ++i) {
        dest_texture_arrays[i] = rgba_texture_arrays_[i].get();
      }
      gl_rgba_transfer_ctx_->setDestinationTextureArrays(std::move(dest_texture_arrays));
    }

    if (init_id_context) {
      gl_id_transfer_ctx_ = TextureTransferContext::create(
          global_context_, cuda_mgr_, comp_device_ctx_, "ID");
      std::vector<gfx::Texture*> textures;
      for (auto const& id_resource : id_texture_arrays_) {
        textures.push_back(id_resource.get());
      }
      gl_id_transfer_ctx_->setDestinationTextureArrays(std::move(textures));
    }

    if (init_accum_context) {
      gl_accum_transfer_ctx_ = TextureTransferContext::create(
          global_context_, cuda_mgr_, comp_device_ctx_, "ACC");
      gl_accum_transfer_ctx_->setDestinationTextureArrays(
          {accumulation_copy_texture_.get()});
    }

    // Register source devices and source textures
    auto* separate_multisamples_pass = global_context_.getSeparateMultiSamplesPass();
    uint32_t texture_array_index = 0;
    for (auto gpu_id : registered_gpus_) {
      gpu_id_to_texture_array_index_map_[gpu_id] = texture_array_index;

      auto& gpu_data = global_context_.getGpuData(gpu_id);
      if (init_rgba_context) {
        auto const& multisample_texture = separate_multisamples_pass->getTexture(gpu_id);
        std::vector<const gfx::Texture*> src_textures{&multisample_texture};
        gl_rgba_transfer_ctx_->registerSourceDevice(
            gpu_data, std::move(src_textures), texture_array_index);
      }
      if (init_id_context) {
        auto* src_framebuffer = gpu_data.getAntiAliasingFramebuffer();
        std::vector<const gfx::Texture*> src_textures(id_attachment_types.size());
        for (size_t i = 0; i < id_attachment_types.size(); ++i) {
          src_textures[i] = src_framebuffer->getTexture(id_attachment_types[i]);
        }
        gl_id_transfer_ctx_->registerSourceDevice(
            gpu_data, std::move(src_textures), texture_array_index);
      }
      if (init_accum_context) {
        // source accumulation cuda resources are not cached, so just register
        // the source device with an empty vector
        gl_accum_transfer_ctx_->registerSourceDevice(gpu_data, {}, texture_array_index);
      }
      texture_array_index++;
    }

    if (init_rgba_context) {
      gl_rgba_transfer_ctx_->buildResources(render_target_width_, render_target_height_);
    }
    if (init_id_context) {
      gl_id_transfer_ctx_->buildResources(render_target_width_, render_target_height_);
    }
    if (init_accum_context) {
      gl_accum_transfer_ctx_->buildResources(render_target_width_, render_target_height_);
    }
  }
}

gfx::Texture* MultiGpuCompositor::getAccumulationTextureArrayPtr() {
  return accumulation_texture_array_.get();
}

void MultiGpuCompositor::createBaseTextureArrays(uint32_t num_gpus) {
  gfx::DeviceContext::ContextGuard ctx_guard(&comp_device_ctx_);

  rgba_texture_arrays_.resize(num_samples_);
  auto& resource_mgr = comp_device_ctx_.getResourceManager();

  gfx::ImageUsageBits usage_bits = ImageUsageBits::kSampledBit |
                                   ImageUsageBits::kTransferDestBit |
                                   ImageUsageBits::kExternalApi;
  for (uint32_t i = 0; i < num_samples_; ++i) {
    rgba_texture_arrays_[i] = resource_mgr.createTexture(
        ResourceTrackingString("MultiGpuCompositor RGBA", i),
        render_target_width_,
        render_target_height_,
        num_gpus,
        PixelFormat::kRGBA8,
        1,
        true,
        usage_bits,
        gfx::get_default_sampler_state_for_format(PixelFormat::kRGBA8));
  }
  if (framebuffer_->supportsHitTest()) {
    id_texture_arrays_.resize(IDIndex::kCount);
    id_texture_arrays_[IDIndex::k1A] = resource_mgr.createTexture(
        ResourceTrackingString("MultiGpuCompositor ID1A"),
        render_target_width_,
        render_target_height_,
        num_gpus,
        PixelFormat::kR32UI,
        1,
        true,
        usage_bits,
        gfx::get_default_sampler_state_for_format(PixelFormat::kR32UI));

    id_texture_arrays_[IDIndex::k1B] = resource_mgr.createTexture(
        ResourceTrackingString("MultiGpuCompositor ID1B"),
        render_target_width_,
        render_target_height_,
        num_gpus,
        PixelFormat::kR32UI,
        1,
        true,
        usage_bits,
        gfx::get_default_sampler_state_for_format(PixelFormat::kR32UI));

    id_texture_arrays_[IDIndex::k2] = resource_mgr.createTexture(
        ResourceTrackingString("MultiGpuCompositor ID2"),
        render_target_width_,
        render_target_height_,
        num_gpus,
        PixelFormat::kR32UI,
        1,
        true,
        usage_bits,
        gfx::get_default_sampler_state_for_format(PixelFormat::kR32UI));
  }
}

void MultiGpuCompositor::createAccumTextureArrays(uint32_t num_accum_textures) {
  gfx::DeviceContext::ContextGuard ctx_guard(&comp_device_ctx_);
  auto& resource_mgr = comp_device_ctx_.getResourceManager();

  if (num_accum_textures > 0) {
    accumulation_texture_array_ = resource_mgr.createTexture(
        ResourceTrackingString("MultiGpuCompositor Accum"),
        render_target_width_,
        render_target_height_,
        num_accum_textures,
        PixelFormat::kR32UI,
        1,
        true,
        ImageUsageBits::kStorageBit | ImageUsageBits::kTransferSrcBit |
            ImageUsageBits::kTransferDestBit,
        gfx::get_default_sampler_state_for_format(PixelFormat::kR32UI));
    accumulation_copy_texture_ = resource_mgr.createTexture(
        ResourceTrackingString("MultiGpuCompositor Accum Cp"),
        render_target_width_,
        render_target_height_,
        1,
        PixelFormat::kR32UI,
        1,
        false,
        ImageUsageBits::kStorageBit | ImageUsageBits::kTransferDestBit |
            ImageUsageBits::kExternalApi,
        gfx::get_default_sampler_state_for_format(PixelFormat::kR32UI));

    // Call clearPixels on the copy array which will transition it to General layout
    // accumulation_texture_array_ is marked as dirty during in the ctor and will be
    // cleared later
    accumulation_copy_texture_->clearPixels();
  }
}

void MultiGpuCompositor::initMaterialResources() {
  auto& shader_mgr = global_context_.getGfxContext().getShaderManager();
  bool do_multisample = (num_samples_ > 1);

  {
    // Create builders for material for standard RGBA and id texture compositing
    auto builders = shader_mgr.createBuilderVector(
        {{"Rendering/fullScreenTriangle.vert"}, {"Rendering/MSMultiGpuComposite.frag"}});
    if (do_multisample) {
      builders[1]->replaceFirstTag("numSamples", std::to_string(num_samples_));
    }
    builders[1]->replaceFirstTag("doMultiSample", std::to_string(do_multisample));
    auto caches = shader_mgr.createCacheVector(std::move(builders));

    // Create the compositing material
    gfx::DeviceContext::ContextGuard ctx_guard(&comp_device_ctx_);
    compositor_material_ =
        comp_device_ctx_.getResourceManager().createMaterial("Multi GPU Comp", caches);
  }

  {
    // Create the ID compositing material
    auto caches = shader_mgr.createCacheVectorFromTemplate(
        {{"Rendering/fullScreenTriangle.vert"}, {"Rendering/multiGpuCompositeIDs.frag"}});
    compositor_id_material_ =
        comp_device_ctx_.getResourceManager().createMaterial("Multi GPU ID Comp", caches);
  }

  {
    // Create builders and material for local accumulation compositing pass
    auto accum_caches = shader_mgr.createCacheVectorFromTemplate(
        {{"Rendering/fullScreenTriangle.vert"},
         {"Rendering/accumulationComposite.frag"}});

    accumulator_material_ = comp_device_ctx_.getResourceManager().createMaterial(
        "Multi GPU Comp Local Accum", accum_caches);
  }

  {
    // Create builders and material for peer accumulation compositing pass
    auto accum_caches = shader_mgr.createCacheVectorFromTemplate(
        {{"Rendering/fullScreenTriangle.vert"},
         {"Rendering/accumulationCompositePeer.frag"}});

    accumulator_peer_material_ = comp_device_ctx_.getResourceManager().createMaterial(
        "Multi GPU Comp Peer Accum", accum_caches);
  }
}

void MultiGpuCompositor::initMaterialResourceBindingCaches() {
  // Compositor materials
  CHECK(compositor_material_);
  CHECK(compositor_id_material_);
  CHECK_GT(rgba_texture_arrays_.size(), size_t(0));

  compositor_material_->clearResourceBindingCache();
  compositor_material_->setSamplerArrayAttribute("rgbaArraySampler",
                                                 rgba_texture_arrays_);

  if (framebuffer_->supportsHitTest()) {
    // TODO: move these to a different descriptor set in vulkan so we can skip
    // them if a render doesn't require them
    CHECK(id_texture_arrays_[IDIndex::k1A]);
    CHECK(id_texture_arrays_[IDIndex::k1B]);
    CHECK(id_texture_arrays_[IDIndex::k2]);
    compositor_material_->setSamplerAttribute("id1AArraySampler",
                                              *id_texture_arrays_[IDIndex::k1A]);
    compositor_material_->setSamplerAttribute("id1BArraySampler",
                                              *id_texture_arrays_[IDIndex::k1B]);
    compositor_material_->setSamplerAttribute("id2ArraySampler",
                                              *id_texture_arrays_[IDIndex::k2]);

    compositor_id_material_->clearResourceBindingCache();
    compositor_id_material_->setSamplerAttribute("id1AArraySampler",
                                                 *id_texture_arrays_[IDIndex::k1A]);
    compositor_id_material_->setSamplerAttribute("id1BArraySampler",
                                                 *id_texture_arrays_[IDIndex::k1B]);
    compositor_id_material_->setSamplerAttribute("id2ArraySampler",
                                                 *id_texture_arrays_[IDIndex::k2]);

    compositor_id_material_->updateDescriptorSets();
  }

  compositor_material_->updateDescriptorSets();
}

void MultiGpuCompositor::initPipelines() {
  //
  // pipeline descriptors
  //

  if (!compositor_pipeline_descriptor_) {
    CHECK(!accumulator_pipeline_descriptor_);
    compositor_pipeline_descriptor_ = std::make_unique<gfx::PipelineDescriptor>();
    accumulator_pipeline_descriptor_ = std::make_unique<gfx::PipelineDescriptor>();
    CHECK(compositor_pipeline_descriptor_);
    CHECK(accumulator_pipeline_descriptor_);
  }

  compositor_pipeline_descriptor_->setEnableMultisample(num_samples_ > 1);

  accumulator_pipeline_descriptor_->clearPushConstantRanges();
  accumulator_pipeline_descriptor_->insertPushConstantRange(
      gfx::ShaderStage::kFragment, 0, sizeof(int32_t));

  //
  // pipelines
  //

  compositor_pipeline_ = comp_device_ctx_.getResourceManager().createPipeline(
      "GL multi-comp composite pass",
      compositor_pipeline_descriptor_.get(),
      compositor_material_.get());

  compositor_id_pipeline_ = comp_device_ctx_.getResourceManager().createPipeline(
      "GL multi-comp composite pass (ID)",
      compositor_pipeline_descriptor_.get(),
      compositor_id_material_.get());

  accumulator_pipeline_ = comp_device_ctx_.getResourceManager().createPipeline(
      "GL multi-comp accumulation pass",
      accumulator_pipeline_descriptor_.get(),
      accumulator_material_.get());

  accumulator_peer_pipeline_ = comp_device_ctx_.getResourceManager().createPipeline(
      "GL multi-comp peer accumulation pass",
      accumulator_pipeline_descriptor_.get(),
      accumulator_peer_material_.get());

  compositor_pipeline_->create(*render_pass_);
  compositor_id_pipeline_->create(*render_pass_id_);

  auto& gpu_data = global_context_.getGpuData(comp_device_ctx_.getGpuId());
  auto const& empty_renderpass = gpu_data.getEmptyRenderPass();
  accumulator_pipeline_->create(empty_renderpass);
  accumulator_peer_pipeline_->create(empty_renderpass);
}

void MultiGpuCompositor::destroyPipelines() {
  if (compositor_pipeline_) {
    comp_device_ctx_.getResourceManager().destroyPipeline(
        std::move(compositor_pipeline_));
  }
  if (compositor_id_pipeline_) {
    comp_device_ctx_.getResourceManager().destroyPipeline(
        std::move(compositor_id_pipeline_));
  }
  if (accumulator_pipeline_) {
    comp_device_ctx_.getResourceManager().destroyPipeline(
        std::move(accumulator_pipeline_));
  }
  if (accumulator_peer_pipeline_) {
    comp_device_ctx_.getResourceManager().destroyPipeline(
        std::move(accumulator_peer_pipeline_));
  }
  compositor_pipeline_descriptor_ = nullptr;
  accumulator_pipeline_descriptor_ = nullptr;
}

void MultiGpuCompositor::compAccumLayerCB(
    uint32_t layer_index,
    const std::vector<gfx::SemaphoreHandle>& signal_semaphores) {
  auto const& gpu_data = global_context_.getGpuData(comp_device_ctx_.getGpuId());
  auto [empty_renderpass, empty_fbo] = gpu_data.getEmptyRenderPassAndFramebuffer();
  comp_device_ctx_.getCommandList()
      .beginRenderPass(empty_renderpass, empty_fbo)
      .setPushConstantUInt32(*accumulator_peer_pipeline_,
                             "layerIndex",
                             gfx::ShaderStage::kFragment,
                             layer_index)
      .drawFullscreen(*accumulator_peer_pipeline_)
      .endRenderPass()
      .flush("MultiGpuComp accum pass",
             gfx::CommandList::SubmitType::kImmediateReturn,
             {},
             signal_semaphores);
}

void MultiGpuCompositor::postPassPerGpuCB(const gfx::DeviceContext& src_device_ctx,
                                          QueryFramebuffer& src_framebuffer,
                                          const QueryRendererContext& render_context,
                                          const int gpu_index,
                                          ScaleAccumRenderState* scale_accum_render_state,
                                          const int accumulator_index) {
#if PROFILE_GPU_CALLBACK
  comp_device_ctx_.getCommandExecutor().waitForCompletion(true);
  auto clock_begin = timer_start();
#endif

  auto src_gpu_id = src_device_ctx.getGpuId();
  RENDER_LOG_SCOPE_P(src_gpu_id);

  auto const& gpu_data = global_context_.getGpuData(comp_device_ctx_.getGpuId());
  auto& src_gpu_data = global_context_.getGpuData(src_gpu_id);

  auto viewport_width = render_context.getWidth();
  auto viewport_height = render_context.getHeight();

#if PROFILE_GPU_CALLBACK
  ScopeGuard profile_guard = [&]() {
    auto const wall_time =
        timer_stop<std::chrono::steady_clock::time_point, std::chrono::microseconds>(
            clock_begin);
    std::cout << "GPU[" << src_gpu_id << "] callback time: " << wall_time << std::endl;
  };
#endif

  // Ensure source gpu is done drawing
  // TODO(scb): This is not strictly necessary, as command submission provides some
  // ordering guarantees. It appears to work correctly without this call, however it would
  // be safer if there were draw semaphores that transfer context operations could wait
  // on, so I'm leaving it for now out of paranoia. Cost is minimal
  src_device_ctx.getCommandExecutor().waitForCompletion(false);

#define DO_ASYNC_ID_BUFFERS 0

#if DO_ASYNC_ID_BUFFERS
  if (render_context.doHitTest()) {
    RENDER_LOG() << "blitting hit test buffers";
    auto ss_fbo = src_gpu_data.getAntiAliasingFramebuffer();
    src_framebuffer.copyToFramebuffer(
        *(ss_fbo), 0, 0, viewport_width, viewport_height, false, true, false, true);
    // TODO: Scope guard to ensure staging command buffers are cleaned up in the event of
    // an error later
  }
#endif

  if (scale_accum_render_state) {
    RENDER_LOG() << "compositing accumulation";

    auto const is_peer_gpu = src_gpu_id != comp_device_ctx_.getGpuId();
    auto const* src_texture_array = src_gpu_data.getAccumTextureArray();
    gfx::DeviceContext::ContextGuard ctx_guard(&comp_device_ctx_, true);

    // Update descriptors to use either the local accumulation texture array or the copy
    // from the transfer context
    // TODO: use two materials, one for peer and one for local and move
    // these descriptor updates out of here
    if (is_peer_gpu) {
      accumulator_peer_material_->clearResourceBindingCache();
      accumulator_peer_material_->setImageLoadStoreAttribute("srcAccumTx",
                                                             *accumulation_copy_texture_);
      accumulator_peer_material_->setImageLoadStoreAttribute(
          "inTxArrayPixelCounter", *accumulation_texture_array_);
      accumulator_peer_material_->updateDescriptorSets();
    } else {
      accumulator_material_->clearResourceBindingCache();
      accumulator_material_->setImageLoadStoreAttribute("srcAccumTxArray",
                                                        *src_texture_array);
      accumulator_material_->setImageLoadStoreAttribute("inTxArrayPixelCounter",
                                                        *accumulation_texture_array_);
      accumulator_material_->updateDescriptorSets();
    }

    auto& cmd_list = comp_device_ctx_.getCommandList();
    comp_device_ctx_.getCommandExecutor().setRenderArea(
        0, 0, viewport_width, viewport_height);

    if (is_accum_texture_dirty_) {
      // Need to clear the texture from the previous mark composite
      accumulation_texture_array_->clearPixels();
      is_accum_texture_dirty_ = false;
    }

    auto layer_cb = [this](auto&&... args) {
      compAccumLayerCB(std::forward<decltype(args)>(args)...);
    };

    // Copy the source TextureArray into the local copy TextureArray
    if (is_peer_gpu) {
      // Copy accumulation texture layers from the source device. As each layer completes
      // the transfer context will call compAccumLayerCB to add the layer to the
      // compositor's texture array
      if (transfer_ctx_) {
        transfer_ctx_->copyTextureArrayFromDevice(
            src_gpu_id,
            *src_texture_array,
            *accumulation_copy_texture_,
            scale_accum_render_state->getNumTextures(),
            layer_cb);
      } else {
        gl_accum_transfer_ctx_->copyTextureArrayFromDevice(
            src_gpu_id,
            src_texture_array,
            scale_accum_render_state->getNumTextures(),
            layer_cb);
      }
    } else {
      // Running locally, so just add the local raster pass accumulation array layers
      // directly to the compositor's array
      // TODO(scb): just use the raster accum texture array for the compositor instead
      // of the dedicated once, saving memory and skipping this block entirely here
      auto [empty_renderpass, empty_fbo] = gpu_data.getEmptyRenderPassAndFramebuffer();
      cmd_list.beginRenderPass(empty_renderpass, empty_fbo)
          .setPushConstantUInt32(*accumulator_pipeline_,
                                 "numAccumTextures",
                                 gfx::ShaderStage::kFragment,
                                 scale_accum_render_state->getNumTextures())
          .drawFullscreen(*accumulator_pipeline_)
          .endRenderPass()
          .flush("MultiGpuComp accum pass",
                 gfx::CommandList::SubmitType::kImmediateReturn);
    }

  } else {
    RENDER_LOG() << "gathering rgba textures";
    if (num_samples_ > 1u) {
      if (transfer_ctx_) {
        transfer_ctx_->copyTexturesFromDevice(
            src_gpu_id, TextureTransferContext::SyncType::kRGBA, rgba_texture_arrays_);
      } else {
        gl_rgba_transfer_ctx_->copyTexturesFromDevice(
            src_gpu_id, TextureTransferContext::SyncType::kRGBA);
      }
    } else {
      // TODO(scb): Fix rendering without multi-sampling
      CHECK(false) << "Disabling multi-sampling is not supported";
    }
  }

  if (render_context.doHitTest()) {
    RENDER_LOG() << "copying hit test data";
#if DO_ASYNC_ID_BUFFERS == 0
    // Only blit if not accumulating
    if (!scale_accum_render_state) {
      auto aaFbo = src_gpu_data.getAntiAliasingFramebuffer();
      src_framebuffer.copyToFramebuffer(
          *(aaFbo), 0, 0, viewport_width, viewport_height, false, true, false);
    }
#endif
    if (transfer_ctx_) {
      transfer_ctx_->copyTexturesFromDevice(
          src_gpu_id, TextureTransferContext::SyncType::kID, id_texture_arrays_);
    } else {
      CHECK(gl_id_transfer_ctx_);
      gl_id_transfer_ctx_->copyTexturesFromDevice(src_gpu_id,
                                                  TextureTransferContext::SyncType::kID);
    }
  }

  // Ensure all pending vulkan command buffers have completed
  // ID buffers are handled first, as these are the last to be transferred. This ensures
  // all command are queued for all transfers before host blocking waits are triggered
  if (transfer_ctx_) {
    transfer_ctx_->waitComplete();
  }

  // Ensure any command buffers on the source gpu are cleaned up
  src_gpu_data.getDeviceContext().getCommandExecutor().waitForCompletion(
      PROFILE_GPU_CALLBACK);

  // Finally wait for the compositor commands
  comp_device_ctx_.getCommandExecutor().waitForCompletion(PROFILE_GPU_CALLBACK);
}

void MultiGpuCompositor::compositePass(const std::set<GpuId>& render_used_gpus,
                                       const std::set<GpuId>& pass_used_gpus,
                                       const QueryRendererContext& render_context,
                                       const int pass_index,
                                       ScaleAccumRenderState* scale_accum_render_state) {
  RENDER_LOG_SCOPE_P(pass_used_gpus) << " pass_index: " << pass_index;
  gfx::DeviceContext::ContextGuard ctx_guard(&comp_device_ctx_);

  auto viewport_width = render_context.getWidth();
  auto viewport_height = render_context.getHeight();
  auto do_hit_test = render_context.doHitTest();

  // TODO(scb): these checks are now superfluous
  CHECK_LE(viewport_width, render_target_width_);
  CHECK_LE(viewport_height, render_target_height_);

  comp_device_ctx_.getCommandExecutor().setRenderArea(
      0, 0, viewport_width, viewport_height);

  if (pass_used_gpus.size() > 0) {
    if (scale_accum_render_state) {
      if (!pass_complete_override_cb_) {
        RENDER_LOG() << "Run accumulation 2nd pass targetting compositor framebuffer";
        global_context_.getAccumRenderer().render(comp_device_ctx_,
                                                  *scale_accum_render_state,
                                                  *accumulation_texture_array_,
                                                  *framebuffer_,
                                                  pass_index == 0,  // clear fbo on pass 0
                                                  false);
      }

      // Set flag so we clear the texture when the next accumulation layer
      // begins rendering
      is_accum_texture_dirty_ = true;

      if (!do_hit_test) {
        // Can just return at this point
        if (pass_complete_override_cb_) {
          RENDER_LOG() << "calling pass complete override callback";
          pass_complete_override_cb_(render_used_gpus,
                                     pass_used_gpus,
                                     render_context,
                                     pass_index,
                                     scale_accum_render_state);
        }
        return;
      }
    }

    RENDER_LOG() << "performing composite";
    {
      // IDs only when accumulating, otherwise full composite (color+id)
      auto& material =
          scale_accum_render_state ? *compositor_id_material_ : *compositor_material_;

      // scope for this actual render pass
      material.setUniformAttribute(
          "usedIndexRangeStart",
          static_cast<int32_t>(
              gpu_id_to_texture_array_index_map_[*pass_used_gpus.begin()]));

      material.setUniformAttribute(
          "usedIndexRangeEnd",
          static_cast<int32_t>(
              gpu_id_to_texture_array_index_map_[*pass_used_gpus.rbegin()]));

      material.setUniformAttribute("usedIndexBitmap", used_texture_array_bitmap_);

      if (!scale_accum_render_state) {
        if (do_hit_test) {
          material.setUniformAttribute("useIds", static_cast<int32_t>(true));
        } else {
          material.setUniformAttribute("useIds", static_cast<int32_t>(false));
        }
      }

      material.setUniformAttribute("passIdx", pass_index);

      auto& cmd_list = comp_device_ctx_.getCommandList();
      // clear on first pass, or always on a distributed leaf
      const bool should_clear = render_context.isLeafRender() || (pass_index == 0);
      if (scale_accum_render_state) {
        // clear/render IDs only
        auto& rp = should_clear ? *render_pass_id_clear_ : *render_pass_id_;
        cmd_list.beginRenderPass(rp, *id_only_pass_framebuffer_)
            .drawFullscreen(*compositor_id_pipeline_);
      } else {
        // clear/render all
        auto& rp = should_clear ? *render_pass_clear_ : *render_pass_;
        cmd_list.beginRenderPass(rp, *framebuffer_->getFramebuffer())
            .drawFullscreen(*compositor_pipeline_);
      }
      cmd_list.endRenderPass().flush("MultiGpuComp comp pass");
    }
  }

  if (pass_complete_override_cb_) {
    RENDER_LOG() << "calling pass complete override callback";
    pass_complete_override_cb_(render_used_gpus,
                               pass_used_gpus,
                               render_context,
                               pass_index,
                               scale_accum_render_state);
  }
}

void MultiGpuCompositor::render(const QueryRendererContext& ctx,
                                const std::set<GpuId>& used_gpus,
                                PassCompleteCBFunc pass_complete_override_cb) {
  ScopeGuard compositeStateHolder = [this] { pass_complete_override_cb_ = nullptr; };

  RENDER_LOG_SCOPE_P(used_gpus);
  // store the overide callback
  pass_complete_override_cb_ = pass_complete_override_cb;

  auto per_pass_gpu_cb = [this](auto&&... args) {
    postPassPerGpuCB(std::forward<decltype(args)>(args)...);
  };

  auto pass_complete_cb = [this](auto&&... args) {
    compositePass(std::forward<decltype(args)>(args)...);
  };

  global_context_.getRenderer().renderPasses(
      ctx, used_gpus, per_pass_gpu_cb, pass_complete_cb);
}

}  // namespace QueryRenderer
