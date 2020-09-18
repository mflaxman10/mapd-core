#include "QueryRenderer/Rendering/DistributedCompositor.h"

#include "GfxDriver/Pipeline/PipelineDescriptor.h"
#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxDriver/Resources/Texture2d.h"
#include "GfxDriver/Resources/Texture2dArray.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"
#include "GfxDriver/Types.h"
#include "QueryRenderer/Interface/Distributed/RawRenderPassData.h"
#include "QueryRenderer/Marks/BaseMark.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Rendering/AccumRenderer.h"
#include "QueryRenderer/Rendering/QueryRenderSMAAPass.h"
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

DistributedCompositor::DistributedCompositor(QueryFramebuffer& framebuffer)
    : framebuffer_{framebuffer}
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
  DeviceContext::ContextGuard ctx_guard(&getDeviceContext(), false);
  destroyResources();
}

void DistributedCompositor::initResources() {
  auto const& device_context = framebuffer_.getDeviceContext();

  DeviceContext::ContextGuard ctx_guard(&device_context, true);

  auto& resource_mgr = device_context.getResourceManager();
  auto& shader_mgr = resource_mgr.getShaderManager();

  auto accum_caches = shader_mgr.createCacheVectorFromTemplate(
      {{"Rendering/fullScreenTriangle.vert"},
       {"Rendering/multiGpuCompositeAccumulator.frag"}});

  accumulator_material_ = resource_mgr.createMaterial("Dist Comp Accum", accum_caches);

  auto caches = shader_mgr.createCacheVectorFromTemplate(
      {{"Rendering/fullScreenTriangle.vert"}, {"Rendering/distributedCompositor.frag"}});
  compositor_material_ = resource_mgr.createMaterial("Dist Comp", caches);

  auto width = framebuffer_.getWidth();
  auto height = framebuffer_.getHeight();

  ImageUsageBits usage_bits =
      ImageUsageBits::kTransferDestBit | ImageUsageBits::kSampledBit;
  rgba_texture_array_ = resource_mgr.createTexture2dArray(
      ResourceTrackingString("DistributedCompositor RGBA"),
      width,
      height,
      num_samples_,
      PixelFormat::kRGBA8,
      1,
      usage_bits);
  id1a_texture_ = QueryFramebuffer::createFboTexture2d(
      ResourceTrackingString("DistributedCompositor ID1A"),
      resource_mgr,
      FboAttachment::ID1A,
      width,
      height,
      1,
      usage_bits);
  id1b_texture_ = QueryFramebuffer::createFboTexture2d(
      ResourceTrackingString("DistributedCompositor ID1B"),
      resource_mgr,
      FboAttachment::ID1B,
      width,
      height,
      1,
      usage_bits);
  id2_texture_ = QueryFramebuffer::createFboTexture2d(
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

  // accumulator PD default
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
  auto const& device_context = framebuffer_.getDeviceContext();
  DeviceContext::ContextGuard ctx_guard(&device_context, true);
  auto& resource_mgr = device_context.getResourceManager();

  resource_mgr.destroyTexture2dArray(std::move(rgba_texture_array_));
  resource_mgr.destroyTexture2d(std::move(id1a_texture_));
  resource_mgr.destroyTexture2d(std::move(id1b_texture_));
  resource_mgr.destroyTexture2d(std::move(id2_texture_));

  if (accumulation_copy_texture_array_) {
    resource_mgr.destroyTexture2dArray(std::move(accumulation_copy_texture_array_));
  }
  if (accumulation_texture_array_) {
    resource_mgr.destroyTexture2dArray(std::move(accumulation_texture_array_));
  }

  compositor_material_ = nullptr;
  accumulator_material_ = nullptr;

  resource_mgr.destroyPipeline(std::move(compositor_pipeline_));
  resource_mgr.destroyPipeline(std::move(accumulator_pipeline_));
  compositor_pipeline_descriptor_ = nullptr;
  accumulator_pipeline_ = nullptr;
}

const DeviceContext& DistributedCompositor::getDeviceContext() const {
  return framebuffer_.getDeviceContext();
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
    rgba_texture_array_->resize(width, height);
    id1a_texture_->resize(width, height);

    if (id1b_texture_) {
      id1b_texture_->resize(width, height);
    }

    id2_texture_->resize(width, height);

    initBaseCompositorMaterialBindingCache();
  }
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
  accumulator_material_->setSamplerAttribute("accumulatorSampler",
                                             *accumulation_copy_texture_array_);
  accumulator_material_->setImageLoadStoreAttribute("inTxPixelCounter",
                                                    *accumulation_texture_array_);
}

void DistributedCompositor::combineAccumulationLayers(
    const DeviceContext& device_context,
    gfx::RenderPass& render_pass,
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
    auto& resource_mgr = device_context.getResourceManager();

    accumulation_copy_texture_array_ = resource_mgr.createTexture2dArray(
        ResourceTrackingString("DistributedCompositor AccumCp"),
        width,
        height,
        max_depth,
        PixelFormat::kR32UI,
        1,
        ImageUsageBits::kSampledBit | ImageUsageBits::kTransferDestBit);
    accumulation_texture_array_ = resource_mgr.createTexture2dArray(
        ResourceTrackingString("DistributedCompositor Accum"),
        width,
        height,
        max_depth,
        PixelFormat::kR32UI,
        1,
        ImageUsageBits::kStorageBit);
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

  auto& cmd_list = device_context.getCommandList();

  cmd_list.clearPixels(*accumulation_texture_array_);

  // deactivate writing to the id/depth buffers - do that by disabling hit/depth
  // on the fbo before binding
  auto const curr_hit_test = framebuffer_.doHitTest();
  auto const curr_depth_test = framebuffer_.doDepthTest();

  ScopeGuard const reset_framebuffer = [&] {
    framebuffer_.setHitTest(curr_hit_test);
    framebuffer_.setDepthTest(curr_depth_test);
  };

  framebuffer_.setHitTest(false);
  framebuffer_.setDepthTest(false);

  device_context.getCommandExecutor().setRenderArea(0, 0, width, height);

  for (auto const& accum_layer_ptr : all_accum_layers) {
    cmd_list.beginRenderPass(render_pass, *framebuffer_.getFramebuffer(), false);
    // TODO: make numAccumTextures a push constant [BE-5366]
    cmd_list.setIntUniformAttribute(*accumulator_material_,
                                    "numAccumTextures",
                                    static_cast<int32_t>(accum_layer_ptr->accum_depth));
    accumulation_copy_texture_array_->setPixels(
        width,
        height,
        accum_layer_ptr->accum_depth,
        PixelFormat::kR32UI,
        accum_layer_ptr->getUncompressedAccumData(width, height).data());
    cmd_list.drawFullscreen(*accumulator_pipeline_);
    cmd_list.endRenderPass().flush();
  }
}

void DistributedCompositor::render(QueryRendererContext& ctx,
                                   const std::vector<RawRenderData>& pixel_data) {
  auto const& device_context = framebuffer_.getDeviceContext();
  // TODO(scb): restore state?
  DeviceContext::ContextGuard ctx_guard(&device_context, false);

  bool do_hit_test = false;
  bool do_depth_test = false;
  int32_t width = 0, height = 0;

  std::array<int, 2> pass_index_range = {std::numeric_limits<int>::max(), -1};
  for (auto& buffer_data : pixel_data) {
    if (!buffer_data.isEmpty()) {
      width = buffer_data.width;
      height = buffer_data.height;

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

  framebuffer_.setHitTest(do_hit_test);
  framebuffer_.setDepthTest(do_depth_test);
  framebuffer_.bind();

  auto& cmd_list = device_context.getCommandList();

  device_context.getCommandExecutor().setRenderArea(0, 0, width, height);
  device_context.clearAttachmentsToZero();

  auto& gpu_data = ctx.getGlobalContext().getGpuData(device_context.getGpuId());
  auto& render_pass = gpu_data.getCommonRenderPass(CommonRenderPassType::kAllAttachments);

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
        CHECK(buffer_data.width == width && buffer_data.height == height);

        if (!itr->second.isEmpty()) {
          if (!pass_found) {
            pass_found = true;
            if (itr->second.isAccumulationLayer()) {
              combineAccumulationLayers(
                  device_context,
                  gpu_data.getCommonRenderPass(CommonRenderPassType::kColorOnly),
                  leaf_itr,
                  pixel_data.end(),
                  i);
              is_accum_pass = true;

              auto mark_configs = ctx.getMarkConfigsForPassIndex(i);
              CHECK(mark_configs.size() >= 1 && mark_configs[0]->hasAccumulator());
              auto scale = mark_configs[0]->getAccumulatorScale();
              CHECK(scale);
              auto* scale_accum_render_state = scale->getAccumRenderState();
              CHECK(scale_accum_render_state);
              scale_accum_render_state->initGpuResources(ctx, true);
              ctx.getGlobalContext().getAccumRenderer().render(
                  *scale_accum_render_state,
                  device_context,
                  framebuffer_,
                  width,
                  height,
                  accumulation_texture_array_.get());

              // restore state that the accum render changed
              framebuffer_.setHitTest(do_hit_test);
              framebuffer_.setDepthTest(do_depth_test);
              framebuffer_.bind();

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
            for (uint32_t sample_index = 0; sample_index < num_samples_; sample_index++) {
              auto* sample_pixels = reinterpret_cast<unsigned char*>(pixels.data()) +
                                    (width * height * 4 * sample_index);
              rgba_texture_array_->setPixelsAtIndex(
                  sample_index, width, height, PixelFormat::kRGBA8, sample_pixels);
            }
          }

          if (do_hit_test) {
            auto row_ids1a_data = itr->second.getUncompressedRowIdsA(width, height);
            CHECK(row_ids1a_data.size());
            id1a_texture_->setPixels(
                width, height, PixelFormat::kR32UI, row_ids1a_data.data());
            if (id1b_texture_) {
              auto row_ids1b_data = itr->second.getUncompressedRowIdsB(width, height);
              CHECK(row_ids1b_data.size());
              id1b_texture_->setPixels(
                  width, height, PixelFormat::kR32UI, row_ids1b_data.data());
              compositor_material_->setUniformAttribute("useIdBSampler",
                                                        static_cast<int32_t>(1));
            } else {
              compositor_material_->setUniformAttribute("useIdBSampler",
                                                        static_cast<int32_t>(0));
            }
            auto table_id_data = itr->second.getUncompressedTableIds(width, height);
            CHECK(table_id_data.size());
            id2_texture_->setPixels(
                width, height, PixelFormat::kR32I, table_id_data.data());
          }

          //
          // the actual render pass here
          //
          if (do_hit_test || !is_accum_pass) {
            // The `clear_to_zero` arg is `false` because we zero attachments above
            cmd_list.beginRenderPass(render_pass, *framebuffer_.getFramebuffer(), false);
            cmd_list.drawFullscreen(*compositor_pipeline_);
            cmd_list.endRenderPass().flush();
          }
        }
      }
    }
  }
}

}  // namespace QueryRenderer
