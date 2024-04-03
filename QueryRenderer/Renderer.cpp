#include "QueryRenderer/Renderer.h"

#include "GfxDriver/RenderDoc/RenderDoc.h"
#include "GfxDriver/RenderLogger.h"
#include "GfxDriver/Resources/Texture.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/Interface/RenderRequestInfo.h"
#include "QueryRenderer/Marks/BaseMark.h"
#include "QueryRenderer/PngData.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Rendering/AccumRenderer.h"
#include "QueryRenderer/Rendering/DistributedCompositor.h"
#include "QueryRenderer/Rendering/HitTestBuffers.h"
#include "QueryRenderer/Rendering/MultiGpuCompositor.h"
#include "QueryRenderer/Rendering/QueryRenderSMAAPass.h"
#include "QueryRenderer/Rendering/SeparateMultiSamplesPass.h"
#include "QueryRenderer/Scales/BaseScale.h"
#include "QueryRenderer/VegaElements.h"
#include "QueryRenderer/VegaParser.h"

#define USE_SSE_UNPREMULT 0
#if USE_SSE_UNPREMULT
#include <nmmintrin.h>
#endif

namespace QueryRenderer {

using ::gfx::DeviceContext;
using ::gfx::PixelFormat;

Renderer::Renderer(GlobalRenderContext& global_context) noexcept
    : global_context_{global_context} {}

void write_debug_png_file(uint32_t width,
                          uint32_t height,
                          QueryFramebuffer* source_fbo,
                          QueryFramebuffer* output_fbo,
                          int index,
                          GpuId gpu_id) {
  // CROOT test/debug code
  source_fbo->copyToFramebuffer(*output_fbo, 0, 0, width, height, true, false, false);
  auto pixels = output_fbo->readColorBuffer(0, 0, width, height);
  PngData png_data(width, height, pixels);
  png_data.writeToFile("render_" + std::to_string(index) + "_" + std::to_string(gpu_id) +
                       ".png");
}

void Renderer::renderPasses(const QueryRendererContext& ctx,
                            const std::set<GpuId>& used_gpus,
                            PerPassGpuCBFunc per_pass_gpu_callback,
                            PassCompleteCBFunc pass_complete_callback) const {
  ScaleAccumRenderState* active_accum_render_state{nullptr};
  int accumulator_index = 0;
  int pass_index = 0;
  std::set<GpuId> pass_gpus;

  RENDER_LOG_SCOPE_P(used_gpus);

  auto const& mark_vector = ctx.vega_elements_->getMarkVector();
  for (size_t i = 0; i < mark_vector.size(); ++i) {
    auto curr_accum_scale = mark_vector[i]->getAccumulatorScale();
    ScaleAccumRenderState* next_accum_render_state =
        curr_accum_scale ? curr_accum_scale->getAccumRenderState() : nullptr;
    if (active_accum_render_state) {
      if (active_accum_render_state != next_accum_render_state) {
        if (pass_complete_callback) {
          pass_complete_callback(
              used_gpus, pass_gpus, ctx, pass_index++, active_accum_render_state);
        }
        pass_gpus.clear();
        accumulator_index = 0;
        if (global_context_.getMultiGpuCompositor()) {
          auto& comp_gpu_data =
              global_context_.getGpuData(global_context_.getCompositorGpuId());
          comp_gpu_data.getAccumTextureArray()->clearPixels();
        }
      } else {
        accumulator_index++;
      }
    } else if (!next_accum_render_state) {
      accumulator_index = 0;
    }
    active_accum_render_state = next_accum_render_state;

    RENDER_LOG() << "Drawing mark " << i
                 << (active_accum_render_state ? " with accum" : "");

    // use AA FBO if this mark is accumulating
    // otherwise regular MS FBO
    // active_accum_render_state is set or cleared per mark
    auto const use_ss_framebuffer = active_accum_render_state ? true : false;
    // First call draw on all gpus
    for (auto gpu_id : used_gpus) {
      auto& gpu_data = global_context_.getGpuData(gpu_id);
      auto const& device_context = gpu_data.getDeviceContext();

      if (accumulator_index == 0 && active_accum_render_state) {
        gpu_data.getAccumTextureArray()->clearPixels();
      }

      auto* ms_framebuffer = gpu_data.getRenderFramebuffer();
      auto* framebuffer =
          use_ss_framebuffer ? gpu_data.getAntiAliasingFramebuffer() : ms_framebuffer;

      RUNTIME_EX_ASSERT(framebuffer != nullptr,
                        "QueryRenderer " + std::string(ctx.getRenderSessionKey()) +
                            ": The framebuffer is not initialized for gpu " +
                            std::to_string(gpu_id) + ". Cannot render.");

      auto& cmd_list = device_context.getCommandList();

      if (i == 0) {
        device_context.getCommandExecutor().setDefaultViewportAndRenderArea(
            0, 0, ctx.getWidth(), ctx.getHeight());
      }

      if (i == 0 || used_gpus.size() > 1 || ctx.isLeafRender()) {
        // clear framebuffer on first pass thru or on every pass if there are more than 1
        // gpus or doing a leaf render (the compositor/aggregator will handle the
        // composite after every pass, and therefore the render framebuffer should be
        // cleared every pass)
        // Use an "empty" renderpass for this, which automatically handles
        // transitioning the images to attachment layout from any other layout

        // we don't need to clear the SS buffer, as all mark accum draws will auto-clear
        // we must ALWAYS just clear the MS buffer, as that's where the final image goes
        cmd_list.pushLabel("renderPasses clear");
        cmd_list
            .beginRenderPass(gpu_data.getCommonRenderPass(
                                 CommonRenderPassType::kAllAttachmentsClear, true),
                             *ms_framebuffer->getFramebuffer())
            .endRenderPass();
        cmd_list.popLabel();
      }

      // TODO(croot): only draw geom on this gpu if the geom is configured to use
      // this gpu
      if (ctx.drawMark(
              i, device_context, *framebuffer->getFramebuffer(), accumulator_index)) {
        pass_gpus.insert(gpu_id);
      }
      // Ensure all commands have been flushed
      if (cmd_list.hasCommands()) {
        cmd_list.flush("renderPasses Mark draw",
                       gfx::CommandList::SubmitType::kImmediateReturn);
      }
    }

    // Loop over all used gpus
    // If we have a per_pass_gpu_callback from the compositor let it finalize things
    // otherwise call the pass (mark) complete callback if we have one
    if (per_pass_gpu_callback) {
      // In distributed the multi-gpu compositor's framebuffer needs to be cleared
      // for every pass (mark layer). This is handled by the per-gpu callback when
      // the first gpu executes
      bool should_clear = ctx.isLeafRender() && pass_index > 0;

      // The compositor can skip alpha compositing into the framebuffer for the first
      // gpu of the first pass, saving texture fetches
      bool should_comp = pass_index > 0;

      for (auto const& gpu_id : pass_gpus) {
        auto& gpu_data = global_context_.getGpuData(gpu_id);
        auto const& device_context = gpu_data.getDeviceContext();
        per_pass_gpu_callback(device_context,
                              use_ss_framebuffer ? *gpu_data.getAntiAliasingFramebuffer()
                                                 : *gpu_data.getRenderFramebuffer(),
                              ctx,
                              should_clear,
                              should_comp,
                              active_accum_render_state,
                              accumulator_index);
        // Ensure all commands have been flushed
        should_comp = true;
        auto& cmd_list = device_context.getCommandList();
        if (cmd_list.hasCommands()) {
          cmd_list.flush("QueryRendererContext gpu callback",
                         gfx::CommandList::SubmitType::kImmediateReturn);
        }
        should_clear = false;
      }
    } else {
      // Ensure all draw calls are complete
      // TODO(scb): this can be replaced with a memory barrier or semaphore
      for (auto gpu_id : pass_gpus) {
        auto& gpu_data = global_context_.getGpuData(gpu_id);
        auto& executor = gpu_data.getDeviceContext().getCommandExecutor();
        executor.waitForCompletion(false);  // wait for vkFences
      }
    }

    if (!active_accum_render_state) {
      if (pass_complete_callback) {
        pass_complete_callback(used_gpus, pass_gpus, ctx, pass_index++, nullptr);
      }
      pass_gpus.clear();
    }
  }

  if (active_accum_render_state) {
    // finish the accumulation by running the blending pass
    if (pass_complete_callback) {
      pass_complete_callback(
          used_gpus, pass_gpus, ctx, pass_index++, active_accum_render_state);
    }
    pass_gpus.clear();
  }

  for (auto gpu_id : used_gpus) {
    global_context_.getGpuData(gpu_id).getDeviceContext().resetCommandPools();
  }
}

// private method called by renderToPixels()
void Renderer::render(QueryRendererContext& ctx, const std::set<GpuId>& used_gpus) const {
  RENDER_LOG_SCOPE_P(used_gpus);
  try {
    // Must be called first to ensure RenderPasses are built before Pipelines
    global_context_.prepareRenderTargets(ctx, used_gpus);

    // update slab wrappers if CUDA allocations changed
    for (auto const& gpu_id : used_gpus) {
      global_context_.updateSlabAddressTableAndBuffers(gpu_id);
    }

    // update everything marked dirty before rendering
    ctx.updateMarksAndBuildShaders();

    int num_gpus_to_render = used_gpus.size();
    auto is_multisampled =
        global_context_.getRasterSampleCount() != gfx::RasterSampleCount::k1;

    if (num_gpus_to_render) {
      if (num_gpus_to_render == 1) {
        // Single gpu, no compositor
        auto const gpu_id = *used_gpus.begin();
        auto& gpu_data = global_context_.getGpuData(gpu_id);
        auto const& device_context = gpu_data.getDeviceContext();
        auto* render_fbo = gpu_data.getRenderFramebuffer();
        if (ctx.doHitTest()) {
          ctx.hit_test_buffers_->createPbo(gpu_id);
        }
        CHECK(render_fbo);

        // Apply accumulation after the mark is finished drawing
        auto pass_complete_callback =
            [&device_context, render_fbo, &ctx, &gpu_data](
                const std::set<GpuId>&,
                const std::set<GpuId>&,
                const QueryRendererContext&,
                int,
                ScaleAccumRenderState* scale_accum_render_state) {
              if (scale_accum_render_state) {
                ctx.getGlobalContext().getAccumRenderer().render(
                    device_context,
                    *scale_accum_render_state,
                    *gpu_data.getAccumTextureArray(),
                    *render_fbo,
                    true);  // do run ID pass
              }
            };

        // Render all the passes
        renderPasses(ctx, {gpu_id}, nullptr, pass_complete_callback);

        // Antialias an copy hit buffers if needed
        auto* aa_fbo =
            runAntialiasingPass(ctx,
                                gpu_data,
                                *render_fbo,
                                SeparateMultiSamplesPass::SourceFramebuffer::kRender);
        if (ctx.doHitTest()) {
          ctx.hit_test_buffers_->updateFromFramebuffer(is_multisampled ? *aa_fbo
                                                                       : *render_fbo);
        }
      } else {
        auto const compositor_gpu_id = global_context_.getCompositorGpuId();
        auto& comp_gpu_data = global_context_.getGpuData(compositor_gpu_id);
        if (ctx.doHitTest()) {
          ctx.hit_test_buffers_->createPbo(compositor_gpu_id);
        }
        auto* compositor = global_context_.getMultiGpuCompositor();
        compositor->render(ctx, used_gpus, nullptr);
        auto& comp_fbo = compositor->getFramebuffer();
        auto* aa_fbo =
            runAntialiasingPass(ctx,
                                comp_gpu_data,
                                comp_fbo,
                                SeparateMultiSamplesPass::SourceFramebuffer::kComp);

        if (ctx.doHitTest()) {
          ctx.hit_test_buffers_->updateFromFramebuffer(is_multisampled ? *aa_fbo
                                                                       : comp_fbo);
        }
      }

      ctx.hit_test_buffers_->setCpuCacheDirty();
    }
  } catch (...) {
    // TODO(scb): Clearing the context seems heavy handed but this is how it was
    // previously handled. Is this required?
    ctx.clear();
    std::rethrow_exception(std::current_exception());
  }
}

QueryFramebuffer* Renderer::runAntialiasingPass(
    const QueryRendererContext& ctx,
    RootPerGpuData& gpu_data,
    QueryFramebuffer& source_fbo,
    SeparateMultiSamplesPass::SourceFramebuffer source) const {
  RENDER_LOG_SCOPE_P(gpu_data.getGpuId());

  auto* output_fbo = gpu_data.getAntiAliasingFramebuffer();
  CHECK(output_fbo);

  // TODO(scb): just pass width/height into here?
  auto const width = ctx.getWidth();
  auto const height = ctx.getHeight();
  global_context_.getSMAAPass().runPass(
      width, height, gpu_data.getDeviceContext(), source);

  // If multi-sampling (color), blit the single sample ID buffers into the target
  if (source_fbo.getRasterSampleCount() != gfx::RasterSampleCount::k1) {
    CHECK_EQ(output_fbo->getRasterSampleCount(), gfx::RasterSampleCount::k1);
    source_fbo.copyToFramebuffer(*output_fbo, 0, 0, width, height, false, true, false);
  }
  return output_fbo;
}

namespace {

std::vector<std::byte> get_concatenated_color_sample_buffers(
    const RootPerGpuData* gpu_data,
    SeparateMultiSamplesPass& separate_multisamples_pass,
    SeparateMultiSamplesPass::SourceFramebuffer source_framebuffer,
    uint32_t width,
    uint32_t height,
    uint32_t num_samples) {
  auto gpu_id = gpu_data->getGpuId();
  RENDER_LOG_SCOPE_P(gpu_id);
  CHECK_GT(num_samples, 1u);

  auto& separate_ms_texture = separate_multisamples_pass.getTexture(gpu_data->getGpuId());
  // validate texture format
  CHECK(separate_ms_texture.getPixelFormat() == PixelFormat::kRGBA8);

  std::vector<std::byte> concatenated_pixels(width * height * 4 * num_samples);

  // fetch textures and copy to output
  for (uint32_t i = 0; i < num_samples; i++) {
    separate_multisamples_pass.runPass(
        gpu_id,
        gpu_data->getCommandList(),
        source_framebuffer,
        SeparateMultiSamplesPass::OutputUsage::kTransferSrc,
        i,
        {},
        {});

    // Ensure SeparateMSPass completed before initiating transfer. This can eventually be
    // replaced with a semaphore and queue transfer barrier
    gpu_data->getDeviceContext().getCommandExecutor().waitForCompletion(false);

    // fetch texture to its area in the buffer
    uint8_t* sample_pixels =
        reinterpret_cast<uint8_t*>(concatenated_pixels.data()) + (width * height * 4 * i);
    size_t buf_size = width * height * 4;
    separate_ms_texture.getPixels(
        width, height, 1, PixelFormat::kRGBA8, sample_pixels, buf_size);
  }

  // this contains all the sample images, one after the other
  return concatenated_pixels;
}

//
//
// Raw data render (Distributed rendering support)
//
//
auto render_raw_pass_complete_single(RootPerGpuData* per_gpu_data,
                                     QueryFramebuffer* antialiasing_fbo,
                                     RawRenderData* raw_data_return,
                                     QueryFramebuffer* render_fbo,
                                     QueryFramebuffer** final_id_fbo) {
  return [per_gpu_data, antialiasing_fbo, raw_data_return, render_fbo, final_id_fbo](
             const std::set<GpuId>& render_used_gpus,
             const std::set<GpuId>& pass_used_gpus,
             const QueryRendererContext& render_context,
             int pass_count,
             ScaleAccumRenderState* scale_accum_render_state) mutable {
    auto width = render_context.getWidth();
    auto height = render_context.getHeight();
    auto raster_sample_count = render_fbo->getRasterSampleCount();
    auto num_samples = render_fbo->getNumSamples();
    if (pass_used_gpus.size()) {
      CHECK(pass_used_gpus.size() == 1);

      auto do_hit_test = render_context.doHitTest();

      IdBufferTuple id_buffers;

      if (scale_accum_render_state) {
        // copy the entire texture array into the linear cpu buffer
        auto const* texture_array = per_gpu_data->getAccumTextureArray();

        auto tx_width = texture_array->getWidth();
        auto tx_height = texture_array->getHeight();
        auto tx_depth = texture_array->getDepth();
        CHECK_LE(width, tx_width);
        CHECK_LE(height, tx_height);
        CHECK_GE(tx_depth, 1u);
        auto num_pixels = tx_width * tx_height * tx_depth;

        std::vector<uint32_t> accum_texture_data(num_pixels);
        uint32_t* raw_data_ptr = &accum_texture_data[0];
        texture_array->getPixels(tx_width,
                                 tx_height,
                                 tx_depth,
                                 PixelFormat::kR32UI,
                                 raw_data_ptr,
                                 sizeof(uint32_t) * num_pixels);

        if (do_hit_test) {
          if (raster_sample_count != gfx::RasterSampleCount::k1) {
            // Id will already be in the single sample framebuffer
            id_buffers = antialiasing_fbo->readIdBuffers(width, height);
            *final_id_fbo = antialiasing_fbo;
          } else {
            id_buffers = render_fbo->readIdBuffers(width, height);
          }
        }

        raw_data_return->addAccumulationRenderPass(pass_count,
                                                   width,
                                                   height,
                                                   tx_width,
                                                   tx_height,
                                                   tx_depth,
                                                   accum_texture_data,
                                                   id_buffers);
      } else {
        if (raster_sample_count != gfx::RasterSampleCount::k1) {
          // Multi-sampling on

          if (do_hit_test) {
            render_fbo->copyToFramebuffer(
                *antialiasing_fbo, 0, 0, width, height, false, true, false);
            id_buffers = antialiasing_fbo->readIdBuffers(width, height);
            *final_id_fbo = antialiasing_fbo;
          }
          auto pixels = get_concatenated_color_sample_buffers(
              per_gpu_data,
              *render_context.getGlobalContext().getSeparateMultiSamplesPass(),
              SeparateMultiSamplesPass::SourceFramebuffer::kRender,
              width,
              height,
              num_samples);

          raw_data_return->addColorRenderPass(
              pass_count, width, height, 4, num_samples, pixels, id_buffers);
        } else {
          // Multi-sampling off

          if (do_hit_test) {
            id_buffers = render_fbo->readIdBuffers(width, height);
          }

          auto pixels = render_fbo->readColorBuffer(0, 0, width, height);

          raw_data_return->addColorRenderPass(
              pass_count, width, height, 4, 1, pixels, id_buffers);
        }
      }
    } else {
      raw_data_return->addEmptyRenderPass(pass_count, width, height);
    }
  };
}

auto render_raw_pass_complete_multi(RootPerGpuData* comp_gpu_data,
                                    RawRenderData* raw_data_return,
                                    QueryFramebuffer* antialiasing_fbo,
                                    MultiGpuCompositor* compositor) {
  return [comp_gpu_data, raw_data_return, antialiasing_fbo, compositor](
             const std::set<GpuId>& render_used_gpus,
             const std::set<GpuId>& pass_used_gpus,
             const QueryRendererContext& render_context,
             int pass_index,
             ScaleAccumRenderState* scale_accum_render_state) {
    if (!pass_used_gpus.empty()) {
      auto& comp_fbo = compositor->getFramebuffer();

      auto width = render_context.getWidth();
      auto height = render_context.getHeight();
      auto raster_sample_count = comp_fbo.getRasterSampleCount();
      auto num_samples = comp_fbo.getNumSamples();
      auto do_hit_test = render_context.doHitTest();

      IdBufferTuple id_buffers;
      if (scale_accum_render_state) {
        // copy accumulation buffers
        auto* tex_array = comp_gpu_data->getAccumTextureArray();
        auto tx_width = tex_array->getWidth();
        auto tx_height = tex_array->getHeight();
        auto tx_depth = tex_array->getDepth();
        CHECK_LE(width, tx_width);
        CHECK_LE(height, tx_height);
        std::vector<uint32_t> tex_array_data(tx_width * tx_height * tx_depth);
        auto buffer_size = tx_width * tx_height * tx_depth * sizeof(uint32_t);
        tex_array->getPixels(tx_width,
                             tx_height,
                             tx_depth,
                             PixelFormat::kR32UI,
                             tex_array_data.data(),
                             buffer_size);

        if (do_hit_test) {
          if (raster_sample_count != gfx::RasterSampleCount::k1) {
            // BLIT the IDs to the single-sample AA FBO
            comp_fbo.copyToFramebuffer(
                *antialiasing_fbo, 0, 0, width, height, false, true, false);
            // and read them from there
            id_buffers = antialiasing_fbo->readIdBuffers(width, height);
          } else {
            // read directly from the compositor FBO
            id_buffers = comp_fbo.readIdBuffers(width, height);
          }
        }

        raw_data_return->addAccumulationRenderPass(pass_index,
                                                   width,
                                                   height,
                                                   tx_width,
                                                   tx_height,
                                                   tx_depth,
                                                   tex_array_data,
                                                   id_buffers);
      } else {
        if (raster_sample_count != gfx::RasterSampleCount::k1) {
          // Multi-sampling on

          if (do_hit_test) {
            // BLIT the single-sample IDs to the AA FBO
            comp_fbo.copyToFramebuffer(
                *antialiasing_fbo, 0, 0, width, height, false, true, false);
            // then read them
            id_buffers = antialiasing_fbo->readIdBuffers(width, height);
          }

          auto pixels = get_concatenated_color_sample_buffers(
              comp_gpu_data,
              *render_context.getGlobalContext().getSeparateMultiSamplesPass(),
              SeparateMultiSamplesPass::SourceFramebuffer::kComp,
              width,
              height,
              num_samples);

          raw_data_return->addColorRenderPass(
              pass_index, width, height, 4, num_samples, pixels, id_buffers);
        } else {
          // Multi-sampling off

          if (do_hit_test) {
            id_buffers = comp_fbo.readIdBuffers(width, height);
          }

          auto pixels = comp_fbo.readColorBuffer(0, 0, width, height);

          raw_data_return->addColorRenderPass(
              pass_index, width, height, 4, 1, pixels, id_buffers);
        }
      }
    }
  };
}

}  // namespace

// Distributed rendering
RawRenderData Renderer::renderRawData(QueryRendererContext& ctx) const {
  RENDER_LOG_SCOPE();
  try {
    auto width = ctx.getWidth();
    auto height = ctx.getHeight();
    auto used_gpus = ctx.getUsedGpus();

    // Must be called first to ensure RenderPasses are built before Pipelines
    global_context_.prepareRenderTargets(ctx, used_gpus);

    // update slab wrappers if CUDA allocations changed
    for (auto const& gpu_id : used_gpus) {
      global_context_.updateSlabAddressTableAndBuffers(gpu_id);
    }

    // update everything marked dirty before rendering
    ctx.updateMarksAndBuildShaders();

    // if this method is called from the aggregator, that means a distributed composite
    // will eventually be executed (see logic in the render callback lambda at the head of
    // LeafAggregator::render() -
    // https://github.com/omnisci/omniscidb-internal/blob/v5.3.0/Distributed/ee/LeafAggregator.cpp#L826),
    // so there's no need to do do asynchronous transfers of id buffers here.
    // TODO(croot): this is a bit ugly as it's removed from the the control logic in
    // LeafAggregator::render. There may be a better way to control this. One such way is
    // an execution policy for this method, which to start could be a simple bool
    // argument.
    auto const use_pbos = ctx.doHitTest() && !ctx.isAggregatorRender();

    RawRenderData raw_data_rtn(width, height);

    int num_gpus_to_render = used_gpus.size();
    if (num_gpus_to_render) {
      QueryFramebuffer* final_id_fbo = nullptr;

      if (num_gpus_to_render == 1) {
        // Single Gpu - no compositor
        // Setup everything and call renderPasses directly
        auto gpu_id = *used_gpus.begin();
        auto& gpu_data = global_context_.getGpuData(gpu_id);
        auto* render_fbo = gpu_data.getRenderFramebuffer();
        auto* aa_fbo = gpu_data.getAntiAliasingFramebuffer();

        // default to this unless changed
        final_id_fbo = render_fbo;

        if (use_pbos) {
          ctx.hit_test_buffers_->createPbo(gpu_id);
        }

        Renderer::renderPasses(
            ctx,
            {gpu_id},
            nullptr,  // no gpu callback
            render_raw_pass_complete_single(
                &gpu_data, aa_fbo, &raw_data_rtn, render_fbo, &final_id_fbo));
      } else {
        // multi-gpu, need to composite
        // Pass everything to the compositor, which will handle the call
        // to renderPasses
        auto compositor_gpu_id = global_context_.getCompositorGpuId();
        auto& comp_gpu_data = global_context_.getGpuData(compositor_gpu_id);

        if (use_pbos) {
          ctx.hit_test_buffers_->createPbo(compositor_gpu_id);
        }

        auto* compositor = global_context_.getMultiGpuCompositor();
        CHECK(compositor);

        auto* aa_fbo = comp_gpu_data.getAntiAliasingFramebuffer();

        compositor->render(ctx,
                           used_gpus,
                           render_raw_pass_complete_multi(
                               &comp_gpu_data, &raw_data_rtn, aa_fbo, compositor));

        final_id_fbo = &compositor->getFramebuffer();
        if (final_id_fbo->getRasterSampleCount() != gfx::RasterSampleCount::k1) {
          // NOTE: any blitting to the aa_fbo would have been done in the
          // render_raw_pass_complete_...() method
          // But we still need to set the fbo to the aa_fbo so pbo copy source is set
          // appropriately.
          final_id_fbo = aa_fbo;
        }

        CHECK(final_id_fbo->getRasterSampleCount() == gfx::RasterSampleCount::k1);
      }

      if (final_id_fbo && use_pbos) {
        ctx.hit_test_buffers_->updateFromFramebuffer(*final_id_fbo);
      }

      ctx.hit_test_buffers_->setCpuCacheDirty();
    }
    return raw_data_rtn;
  } catch (...) {
    // TODO(scb): Clearing the context seems heavy handed but this is how it was
    // previously handled. Is this required?
    ctx.clear();
    std::rethrow_exception(std::current_exception());
  }
}

namespace {
#if USE_SSE_UNPREMULT
// TODO(scb) function dispatch based on cpuinfo
void unpremultiply_pixels(uint32_t width, uint32_t height, uint8_t* p) {
  uint32_t num_elems = width * height;

  for (uint32_t i = 0; i < num_elems; ++i) {
    uint8_t a = p[3];
    if (a) {
      // unpack bytes
      __m128i xmm_i = _mm_cvtepu8_epi32(*(__m128i*)p);

      // convert to float
      __m128 xmm_fl = _mm_cvtepi32_ps(xmm_i);

      const __m128 scale = _mm_set_ps1(255.0f / (float)a);
      xmm_fl = _mm_mul_ps(xmm_fl, scale);

      // back to int
      xmm_i = _mm_cvtps_epi32(xmm_fl);

      // pack to 16
      xmm_i = _mm_packus_epi32(xmm_i, xmm_i);

      // pack to 8 and extract low 32-bits
      xmm_i = _mm_packus_epi16(xmm_i, xmm_i);

      *(int*)p = _mm_cvtsi128_si32(xmm_i);
      p[3] = a;
    }
    p += 4;
  }
}
#else
void unpremultiply_pixels(uint32_t width, uint32_t height, unsigned char* p) {
  uint32_t num_elems = width * height;
  for (uint32_t i = 0; i < num_elems; ++i) {
    if (p[3]) {
      float mu = (255.0f / (float)p[3]);
      p[0] = static_cast<uint8_t>((float)p[0] * mu);
      p[1] = static_cast<uint8_t>((float)p[1] * mu);
      p[2] = static_cast<uint8_t>((float)p[2] * mu);
    }
    p += 4;
  }
}
#endif
}  // namespace

RenderPixels Renderer::renderToPixels(QueryRendererContext& ctx) const {
#if ENABLE_RENDERDOC
  renderdoc::begin_frame_capture();
  ScopeGuard end_capture = []() { renderdoc::end_frame_capture(); };
#endif
  auto used_gpus = ctx.getUsedGpus();
  RENDER_LOG_SCOPE_P(used_gpus);
  render(ctx, used_gpus);

  try {
    auto width = ctx.getWidth();
    auto height = ctx.getHeight();

    std::vector<std::byte> pixels;

    // TODO(scb): should we ever be able to even get here if numGpus < 1?
    int num_gpus = used_gpus.size();
    if (num_gpus) {
      if (num_gpus > 1) {
        auto* compositor = global_context_.getMultiGpuCompositor();
        CHECK(compositor);
        auto const& device_context = compositor->getDeviceContext();
        auto& comp_gpu_data = global_context_.getGpuData(device_context.getGpuId());
        RENDER_LOG() << "Reading color buffer from compositor's gpu "
                     << device_context.getGpuId();

        auto* antialiasing_fbo = comp_gpu_data.getAntiAliasingFramebuffer();
        if (antialiasing_fbo) {
          RENDER_LOG() << "using global antialiasing framebuffer";
          pixels = antialiasing_fbo->readColorBuffer(0, 0, width, height);
        } else {
          RENDER_LOG() << "reading directly from compositor's framebuffer";
          pixels = compositor->getFramebuffer().readColorBuffer(0, 0, width, height);
        }
      } else {
        auto& gpu_data = global_context_.getGpuData(*used_gpus.begin());
        auto* antialiasing_fbo = gpu_data.getAntiAliasingFramebuffer();
        if (!antialiasing_fbo) {
          antialiasing_fbo = gpu_data.getRenderFramebuffer();
        }

        pixels = antialiasing_fbo->readColorBuffer(0, 0, width, height);
      }
      // @TODO(se) leave unpremultiply here as it may become a GPU pass later
      if (!ctx.getViewRenderOptions().premultiplied_alpha) {
        unpremultiply_pixels(
            width, height, reinterpret_cast<unsigned char*>(pixels.data()));
      }
    } else if (width > 0 && height > 0) {
      // empty image
      pixels.resize(width * height * 4, std::byte(0));

      if (ctx.doHitTest()) {
        ctx.hit_test_buffers_->resetCpuCache();
      }
    }
    return RenderPixels(std::move(pixels), width, height);
  } catch (...) {
    // TODO(scb): Clearing the context seems heavy handed but this is how it was
    // previously handled. Is this required?
    ctx.clear();
    std::rethrow_exception(std::current_exception());
  }
}

RenderPixels Renderer::compositeRenderDataToPixels(
    QueryRendererContext& ctx,
    const std::vector<RawRenderData>& buffers) const {
  RENDER_LOG_SCOPE();
  try {
    auto width = ctx.getWidth();
    auto height = ctx.getHeight();

    // BE-3915
    // this should never be the case, but tolerate it just in case
    // @TODO remove this if proven impossible
    if (buffers.empty()) {
      if (ctx.doHitTest()) {
        ctx.hit_test_buffers_->resetCpuCache();
      }
      return RenderPixels(width, height);
    }

    // determine max number of pixel samples in the buffers
    // and validate that all buffers with pixel data (those
    // where num_pixel_channels > 0) have the same num_pixel_samples
    int max_num_pixel_samples = 0;
    int last_num_pixel_samples = -1;
    bool any_valid_buffers = false;
    for (auto const& buffer : buffers) {
      if (!buffer.isEmpty()) {
        CHECK_EQ(static_cast<uint32_t>(buffer.width), width);
        CHECK_EQ(static_cast<uint32_t>(buffer.height), height);
        any_valid_buffers = true;
      }
      for (auto const& pass_data : buffer.raw_pass_data) {
        auto const& this_num_pixel_channels = pass_data.second.num_pixel_channels;
        if (this_num_pixel_channels > 0) {
          auto const& this_num_pixel_samples = pass_data.second.num_pixel_samples;
          max_num_pixel_samples = std::max(max_num_pixel_samples, this_num_pixel_samples);
          if (last_num_pixel_samples < 0) {
            last_num_pixel_samples = this_num_pixel_samples;
          } else {
            CHECK_EQ(this_num_pixel_samples, last_num_pixel_samples);
          }
        }
      }
    }

    if (!any_valid_buffers) {
      if (ctx.doHitTest()) {
        ctx.hit_test_buffers_->resetCpuCache();
      }
      return RenderPixels(width, height);
    }

    // update everything marked dirty before rendering
    // accumulation 2nd pass requires scales to be up to date
    ctx.updateMarksAndBuildShaders();

    auto* dist_compositor = global_context_.getDistributedCompositor(ctx);
    CHECK(dist_compositor);

    auto const& device_context = dist_compositor->getDeviceContext();
    auto gpu_id = device_context.getGpuId();
    global_context_.prepareRenderTargets(ctx, std::set<GpuId>{gpu_id});
    if (ctx.doHitTest()) {
      ctx.hit_test_buffers_->createPbo(device_context.getGpuId(), width, height);
    }

    // update slab wrappers if CUDA allocations changed
    global_context_.updateSlabAddressTableAndBuffers(gpu_id);

    auto& gpu_data = global_context_.getGpuData(device_context.getGpuId());

    // get the FBO the compositor is rendering into
    auto* fbo = dist_compositor->getFramebuffer();
    CHECK(fbo);

    device_context.getCommandExecutor().setDefaultViewportAndRenderArea(
        0, 0, width, height);

    // render the image
    dist_compositor->render(ctx, buffers, width, height);

    // do final SMAA and BLIT to single-sample target
    auto* aa_fbo = runAntialiasingPass(
        ctx, gpu_data, *fbo, SeparateMultiSamplesPass::SourceFramebuffer::kRender);
    if (fbo->getRasterSampleCount() != gfx::RasterSampleCount::k1) {
      fbo = aa_fbo;
    }

    // fetch IDs
    if (ctx.doHitTest()) {
      ctx.hit_test_buffers_->updateFromFramebuffer(*fbo);
    }

    // now fetch the color buffer
    auto pixels = fbo->readColorBuffer(0, 0, width, height);

    // mark the host row id/table id caches as dirty
    ctx.hit_test_buffers_->setCpuCacheDirty();

    // @TODO(se) leave unpremultiply here as it may become a GPU pass later
    if (!ctx.getViewRenderOptions().premultiplied_alpha) {
      unpremultiply_pixels(
          width, height, reinterpret_cast<unsigned char*>(pixels.data()));
    }
    return RenderPixels(std::move(pixels), width, height);
  } catch (...) {
    // TODO(scb): Clearing the context seems heavy handed but this is how it was
    // previously handled. Is this required?
    ctx.clear();
    std::rethrow_exception(std::current_exception());
  }
}

}  // namespace QueryRenderer
