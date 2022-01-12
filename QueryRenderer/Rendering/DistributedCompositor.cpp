#include "QueryRenderer/Rendering/DistributedCompositor.h"

#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/Resources/Texture.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "GfxDriver/Types.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/Interface/Distributed/RawRenderPassData.h"
#include "QueryRenderer/Marks/BaseMark.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Rendering/AccumRenderer.h"
#include "QueryRenderer/ResourceTracking.h"
#include "Shared/measure.h"
#include "Shared/scope.h"

using ::gfx::DeviceContext;
using ::gfx::ImageUsageBits;
using ::gfx::InterleavedBufferLayout;
using ::gfx::InterleavedBufferLayoutShPtr;
using ::gfx::PixelFormat;
using ::gfx::ShaderManager;
using ::gfx::TextureSamplerState;

// TODO(scb) Once we can count on glslang, use a header with defines
// for selection and make it sharable between with the shader and standard
// compositor which uses the same selection method
#define COMP_FUNC_COLOR_SELECTOR 0
#define COMP_FUNC_ID_SELECTOR 1

namespace QueryRenderer {

using ShaderBuilder = ::gfx::ShaderManager::Builder;

DistributedCompositor::DistributedCompositor(const GlobalRenderContext& global_context,
                                             QueryFramebuffer& framebuffer)
    : global_context_{global_context}
    , device_context_{framebuffer.getDeviceContext()}
    , framebuffer_{framebuffer}
    , rgba_texture_array_{nullptr}
    , id1a_texture_{nullptr}
    , id1b_texture_{nullptr}
    , id2_texture_{nullptr}
    , accumulation_copy_texture_array_{nullptr}
    , accumulation_texture_array_{nullptr}
    , num_samples_{framebuffer.getNumSamples()} {
  initResources();
}

DistributedCompositor::~DistributedCompositor() {
  DeviceContext::ContextGuard ctx_guard(&device_context_, false);
  destroyResources();
}

void DistributedCompositor::initResources() {
  DeviceContext::ContextGuard ctx_guard(&device_context_, true);

  auto& resource_mgr = device_context_.getResourceManager();
  auto& shader_mgr = resource_mgr.getShaderManager();

  auto accum_caches = shader_mgr.createCacheVectorFromTemplate(
      {{"Rendering/fullScreenTriangle.vert"}, {"Rendering/accumulationComposite.frag"}});

  accumulator_material_ = resource_mgr.createMaterial("Dist Comp Accum", accum_caches);

  auto caches = shader_mgr.createCacheVectorFromTemplate(
      {{"Rendering/fullScreenTriangle.vert"}, {"Rendering/distributedCompositor.frag"}});
  compositor_material_ = resource_mgr.createMaterial("Dist Comp", caches);

  auto width = framebuffer_.getWidth();
  auto height = framebuffer_.getHeight();

  ImageUsageBits usage_bits =
      ImageUsageBits::kTransferDestBit | ImageUsageBits::kSampledBit;
  rgba_texture_array_ = resource_mgr.createTexture(
      ResourceTrackingString("DistributedCompositor RGBA"),
      width,
      height,
      num_samples_,
      PixelFormat::kRGBA8,
      1,
      true,
      usage_bits,
      gfx::get_default_sampler_state_for_format(PixelFormat::kRGBA8));
  id1a_texture_ = QueryFramebuffer::createFboTexture(
      ResourceTrackingString("DistributedCompositor ID1A"),
      resource_mgr,
      FboAttachment::ID1A,
      width,
      height,
      1,
      usage_bits);
  id1b_texture_ = QueryFramebuffer::createFboTexture(
      ResourceTrackingString("DistributedCompositor ID1B"),
      resource_mgr,
      FboAttachment::ID1B,
      width,
      height,
      1,
      usage_bits);
  id2_texture_ = QueryFramebuffer::createFboTexture(
      ResourceTrackingString("DistributedCompositor ID2"),
      resource_mgr,
      FboAttachment::ID2,
      width,
      height,
      1,
      usage_bits);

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

  compositor_pipeline_descriptor_->setEnableMultisample(true);

  accumulator_pipeline_descriptor_->clearPushConstantRanges();
  accumulator_pipeline_descriptor_->insertPushConstantRange(
      gfx::ShaderStage::kFragment, 0, sizeof(int32_t));

  //
  // pipelines
  //

  compositor_pipeline_ =
      resource_mgr.createPipeline("DistComp composite",
                                  compositor_pipeline_descriptor_.get(),
                                  compositor_material_.get());

  accumulator_pipeline_ =
      resource_mgr.createPipeline("DistComp accumulate",
                                  accumulator_pipeline_descriptor_.get(),
                                  accumulator_material_.get());

  initBaseCompositorMaterialBindingCache();
}

void DistributedCompositor::destroyResources() {
  DeviceContext::ContextGuard ctx_guard(&device_context_, true);
  auto& resource_mgr = device_context_.getResourceManager();

  if (rgba_texture_array_) {
    resource_mgr.destroyTexture(std::move(rgba_texture_array_));
  }
  if (id1a_texture_) {
    resource_mgr.destroyTexture(std::move(id1a_texture_));
  }
  if (id1b_texture_) {
    resource_mgr.destroyTexture(std::move(id1b_texture_));
  }
  if (id2_texture_) {
    resource_mgr.destroyTexture(std::move(id2_texture_));
  }

  if (accumulation_copy_texture_array_) {
    resource_mgr.destroyTexture(std::move(accumulation_copy_texture_array_));
  }
  if (accumulation_texture_array_) {
    resource_mgr.destroyTexture(std::move(accumulation_texture_array_));
  }

  compositor_material_ = nullptr;
  accumulator_material_ = nullptr;

  if (compositor_pipeline_) {
    resource_mgr.destroyPipeline(std::move(compositor_pipeline_));
  }
  if (accumulator_pipeline_) {
    resource_mgr.destroyPipeline(std::move(accumulator_pipeline_));
  }
  compositor_pipeline_descriptor_ = nullptr;
  accumulator_pipeline_ = nullptr;
}

const DeviceContext& DistributedCompositor::getDeviceContext() const {
  return device_context_;
}

uint32_t DistributedCompositor::getWidth() const {
  return (rgba_texture_array_ ? rgba_texture_array_->getWidth() : 0);
}

uint32_t DistributedCompositor::getHeight() const {
  return (rgba_texture_array_ ? rgba_texture_array_->getHeight() : 0);
}

void DistributedCompositor::prepareRenderTargets(const uint32_t width,
                                                 const uint32_t height) {
  if ((width != getWidth()) || (height != getHeight())) {
    rgba_texture_array_->resize(width, height, num_samples_);
    id1a_texture_->resize(width, height, 1);

    if (id1b_texture_) {
      id1b_texture_->resize(width, height, 1);
    }

    id2_texture_->resize(width, height, 1);

    initBaseCompositorMaterialBindingCache();
  }

  //
  // create pipelines
  // not sure this is the right place, but multi-comp does it here
  // (although in a sub-function)
  // not using a ContextGuard as this is relevant to Vulkan only
  // @TODO(se/scb) discuss
  //

  auto& gpu_data = global_context_.getGpuData(device_context_.getGpuId());
  compositor_pipeline_->create(
      gpu_data.getCommonRenderPass(CommonRenderPassType::kAllAttachments, true));
  accumulator_pipeline_->create(gpu_data.getEmptyRenderPassAndFramebuffer().first);
}

void DistributedCompositor::initBaseCompositorMaterialBindingCache() {
  compositor_material_->clearResourceBindingCache();
  compositor_material_->setSamplerAttribute("rgbaSamplerArray", *rgba_texture_array_);
  compositor_material_->setSamplerAttribute("id1ASampler", *id1a_texture_);
  compositor_material_->setSamplerAttribute("id1BSampler", *id1b_texture_);
  compositor_material_->setSamplerAttribute("id2Sampler", *id2_texture_);
}

void DistributedCompositor::initAccumMaterialBindingCache() {
  accumulator_material_->clearResourceBindingCache();
  accumulator_material_->setImageLoadStoreAttribute("srcAccumTxArray",
                                                    *accumulation_copy_texture_array_);
  accumulator_material_->setImageLoadStoreAttribute("inTxArrayPixelCounter",
                                                    *accumulation_texture_array_);
}

void DistributedCompositor::combineAccumulationLayers(
    const std::vector<RawRenderData>::const_iterator& start_data_itr,
    const std::vector<RawRenderData>::const_iterator& end_data_itr,
    const int layer_index) {
  auto width = start_data_itr->width;
  auto height = start_data_itr->height;

  // need to find the max depth of all the layers contributing to this accumulation
  // to properly set the size of the texture array
  std::vector<const RawPassData*> all_accum_layers;
  int32_t max_depth{0};
  for (auto itr = start_data_itr; itr != end_data_itr; itr++) {
    auto pass_itr = itr->raw_pass_data.find(layer_index);
    if (pass_itr == itr->raw_pass_data.end() || pass_itr->second.isEmpty()) {
      continue;
    }
    all_accum_layers.push_back(&pass_itr->second);
    max_depth = std::max(max_depth, all_accum_layers.back()->accum_depth);
  }

  if (!accumulation_copy_texture_array_) {
    auto& resource_mgr = device_context_.getResourceManager();

    accumulation_copy_texture_array_ = resource_mgr.createTexture(
        ResourceTrackingString("DistributedCompositor AccumCp"),
        width,
        height,
        max_depth,
        PixelFormat::kR32UI,
        1,
        true,
        ImageUsageBits::kStorageBit | ImageUsageBits::kTransferDestBit,
        gfx::get_default_sampler_state_for_format(PixelFormat::kR32UI));
    accumulation_texture_array_ = resource_mgr.createTexture(
        ResourceTrackingString("DistributedCompositor Accum"),
        width,
        height,
        max_depth,
        PixelFormat::kR32UI,
        1,
        true,
        ImageUsageBits::kStorageBit | ImageUsageBits::kTransferDestBit,
        gfx::get_default_sampler_state_for_format(PixelFormat::kR32UI));
    initAccumMaterialBindingCache();
  } else {
    if (static_cast<uint32_t>(width) > accumulation_copy_texture_array_->getWidth() ||
        static_cast<uint32_t>(height) > accumulation_copy_texture_array_->getHeight() ||
        static_cast<uint32_t>(max_depth) !=
            accumulation_copy_texture_array_->getDepth()) {
      accumulation_copy_texture_array_->resize(width, height, max_depth);
      accumulation_texture_array_->resize(width, height, max_depth);
      initAccumMaterialBindingCache();
    }
  }

  auto& cmd_list = device_context_.getCommandList();
  auto& gpu_data = global_context_.getGpuData(device_context_.getGpuId());

  cmd_list.clearTexture(*accumulation_texture_array_);

  device_context_.getCommandExecutor().setDefaultViewportAndRenderArea(
      0, 0, width, height);
  auto [empty_renderpass, empty_fbo] = gpu_data.getEmptyRenderPassAndFramebuffer();

  accumulator_material_->updateDescriptorSets();

  for (auto const& accum_layer_ptr : all_accum_layers) {
    accumulation_copy_texture_array_->setPixels(
        width,
        height,
        accum_layer_ptr->accum_depth,
        PixelFormat::kR32UI,
        accum_layer_ptr->getUncompressedAccumData(width, height).data());

    cmd_list.pushLabel("DistComp accum");
    cmd_list.beginRenderPass(empty_renderpass, empty_fbo);
    cmd_list.setPushConstantUInt32(*accumulator_pipeline_,
                                   "numAccumTextures",
                                   gfx::ShaderStage::kFragment,
                                   accum_layer_ptr->accum_depth);
    cmd_list.drawFullscreen(*accumulator_pipeline_);
    cmd_list.endRenderPass().popLabel().flush("DistComp combine accum");
  }
}

void DistributedCompositor::render(QueryRendererContext& ctx,
                                   const std::vector<RawRenderData>& pixel_data,
                                   const uint32_t width,
                                   const uint32_t height) {
  // TODO(scb): restore state?
  DeviceContext::ContextGuard ctx_guard(&device_context_, false);

  bool do_hit_test = ctx.doHitTest();

  // if the render is intentionally blank, this will capture nothing
  std::array<int, 2> pass_index_range = {std::numeric_limits<int>::max(), -1};
  for (auto& buffer_data : pixel_data) {
    if (!buffer_data.isEmpty()) {
      pass_index_range[0] =
          std::min(pass_index_range[0], buffer_data.raw_pass_data.begin()->first);
      pass_index_range[1] =
          std::max(pass_index_range[1], buffer_data.raw_pass_data.rbegin()->first);

      if (!do_hit_test) {
        for (auto& pass_data_itr : buffer_data.raw_pass_data) {
          if (!pass_data_itr.second.isEmpty() && pass_data_itr.second.rowids_a.size()) {
            do_hit_test = true;
            break;
          }
        }
      }
    }
  }

  auto& cmd_list = device_context_.getCommandList();
  auto& gpu_data = global_context_.getGpuData(device_context_.getGpuId());

  // clear
  {
    cmd_list.pushLabel("DistComp clear")
        .beginRenderPass(gpu_data.getCommonRenderPass(
                             CommonRenderPassType::kAllAttachmentsClear, true),
                         *framebuffer_.getFramebuffer())
        .endRenderPass()
        .popLabel()
        .flush("DistComp clear");
  }

  auto& render_pass =
      gpu_data.getCommonRenderPass(CommonRenderPassType::kAllAttachments, true);

  for (int i = pass_index_range[0]; i <= pass_index_range[1]; i++) {
    bool pass_found{false};
    bool is_accum_pass{false};
    for (auto leaf_itr = pixel_data.begin(); leaf_itr != pixel_data.end(); leaf_itr++) {
      auto& buffer_data = *leaf_itr;
      if (!buffer_data.isEmpty()) {
        auto itr = buffer_data.raw_pass_data.find(i);
        if (itr == buffer_data.raw_pass_data.end()) {
          continue;
        }
        if (!itr->second.isEmpty()) {
          if (!pass_found) {
            pass_found = true;
            if (itr->second.isAccumulationLayer()) {
              combineAccumulationLayers(leaf_itr, pixel_data.end(), i);
              is_accum_pass = true;

              auto mark_configs = ctx.getMarkConfigsForPassIndex(i);
              CHECK(mark_configs.size() >= 1 && mark_configs[0]->hasAccumulator());
              auto scale = mark_configs[0]->getAccumulatorScale();
              CHECK(scale);
              auto* scale_accum_render_state = scale->getAccumRenderState();
              CHECK(scale_accum_render_state);
              scale_accum_render_state->initGpuResources(ctx, true);

              // force SS FB to ShaderReadOnly (can be in TransferSrc in distrib)
              // force MS FB to Attachment (can be in mixed ShaderReadOnly/TransferSrc in
              // distrib)
              auto& cmd_list = device_context_.getCommandList();
              cmd_list.transitionFramebufferLayout(
                  *gpu_data.getAntiAliasingFramebuffer()->getFramebuffer(),
                  gfx::ImageLayout::kShaderReadOnly);
              cmd_list.transitionFramebufferLayout(
                  *gpu_data.getRenderFramebuffer()->getFramebuffer(),
                  gfx::ImageLayout::kAttachment);

              global_context_.getAccumRenderer().render(
                  device_context_,
                  *scale_accum_render_state,
                  *accumulation_texture_array_.get(),
                  framebuffer_,
                  false,   // don't clear framebuffer
                  false);  // don't run ID pass

              compositor_material_->setUniformAttribute("functionSelector",
                                                        COMP_FUNC_ID_SELECTOR);
            } else {
              compositor_material_->setUniformAttribute("functionSelector",
                                                        COMP_FUNC_COLOR_SELECTOR);
            }
          }

          CHECK((!do_hit_test ||
                 (!itr->second.rowids_a.empty() && !itr->second.table_ids.empty())));

          if (!is_accum_pass) {
            auto pixels = itr->second.getUncompressedPixels(width, height);
            CHECK(pixels.size());
            rgba_texture_array_->setPixels(
                width, height, num_samples_, PixelFormat::kRGBA8, pixels.data());
          } else {
            // avoid UNDEFINED layout Validation Error if the first mark is accumulating
            // this texture is bound even though it's not read when in COLOR mode
            // @TODO(se/scb) remove when we split the final dist comp into two passes
            rgba_texture_array_->clearPixels();
          }

          if (do_hit_test) {
            auto row_ids1a_data = itr->second.getUncompressedRowIdsA(width, height);
            CHECK(row_ids1a_data.size());
            id1a_texture_->setPixels(
                width, height, 1, PixelFormat::kR32UI, row_ids1a_data.data());
            if (id1b_texture_) {
              auto row_ids1b_data = itr->second.getUncompressedRowIdsB(width, height);
              CHECK(row_ids1b_data.size());
              id1b_texture_->setPixels(
                  width, height, 1, PixelFormat::kR32UI, row_ids1b_data.data());
              compositor_material_->setUniformAttribute("useIdBSampler",
                                                        static_cast<int32_t>(1));
            } else {
              compositor_material_->setUniformAttribute("useIdBSampler",
                                                        static_cast<int32_t>(0));
            }
            auto table_id_data = itr->second.getUncompressedTableIds(width, height);
            CHECK(table_id_data.size());
            id2_texture_->setPixels(
                width, height, 1, PixelFormat::kR32UI, table_id_data.data());
          }

          compositor_material_->updateDescriptorSets();

          //
          // the actual render pass here
          //
          if (do_hit_test || !is_accum_pass) {
            cmd_list.pushLabel("DistComp comp");
            cmd_list.beginRenderPass(render_pass, *framebuffer_.getFramebuffer());
            cmd_list.drawFullscreen(*compositor_pipeline_);
            cmd_list.endRenderPass().flush("DistComp comp pass");
          }
        }
      }
    }
  }
}

}  // namespace QueryRenderer
