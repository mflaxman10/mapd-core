#include "QueryRenderer/QueryRenderer.h"

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/RenderLogger.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/Marks/BaseMark.h"
#include "QueryRenderer/Projections/Projection.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Rendering/AccumRenderer.h"
#include "QueryRenderer/Rendering/DistributedRenderBufferCompositor.h"
#include "QueryRenderer/Rendering/HitTestBuffers.h"
#include "QueryRenderer/Rendering/QueryRenderCompositor.h"
#include "QueryRenderer/Rendering/QueryRenderSMAAPass.h"
#include "QueryRenderer/Rendering/SeparateMultiSamplesPass.h"
#include "QueryRenderer/VegaParser.h"

using namespace gl;

#define USE_SSE_UNPREMULT 0
#if USE_SSE_UNPREMULT
#include <nmmintrin.h>
#endif

namespace QueryRenderer {

using ::gfx::DeviceContext;
using ::gfx::PixelFormat;
using ::gfx::GL::OpenGLContext;

QueryRenderer::QueryRenderer(GlobalRenderContext& globalContext) noexcept
    : global_context_(globalContext) {}

void write_debug_png_file(size_t width,
                          size_t height,
                          QueryFramebuffer* srcFbo,
                          QueryFramebuffer* outputFbo,
                          int index,
                          GpuId gpuId) {
  // CROOT test/debug code
  srcFbo->copyToFramebuffer(*outputFbo, 0, 0, width, height, true, false, false);
  auto pixels = outputFbo->readColorBuffer(0, 0, width, height);
  PngData png_data(width, height, pixels);
  png_data.writeToFile("render_" + std::to_string(index) + "_" + std::to_string(gpuId) +
                       ".png");
}

void QueryRenderer::renderPasses(const QueryRendererContext& ctx,
                                 const std::set<GpuId>& usedGpus,
                                 PerPassGpuCBFunc perPassGpuCB,
                                 PassCompleteCBFunc passCompleteCB) const {
  ScaleAccumRenderState* active_accum_render_state{nullptr};
  ScaleAccumRenderState* prev_accum_render_state{nullptr};
  ScaleAccumRenderState* curr_accum_render_state{nullptr};
  int accumulator_index = 0;
  int pass_index = 0;
  int gpu_index = 0;
  auto do_hit_test = ctx.doHitTest();
  std::set<GpuId> pass_gpus;

  RENDER_LOG_SCOPE_P(usedGpus);

  for (size_t i = 0; i < ctx.mark_configs_.size(); ++i) {
    auto curr_accum_scale = ctx.mark_configs_[i]->getAccumulatorScale();
    curr_accum_render_state =
        curr_accum_scale ? curr_accum_scale->getAccumRenderState() : nullptr;
    if (active_accum_render_state) {
      if (active_accum_render_state != curr_accum_render_state) {
        if (passCompleteCB) {
          passCompleteCB(
              usedGpus, pass_gpus, ctx, pass_index++, active_accum_render_state);
        }
        prev_accum_render_state = active_accum_render_state;
        pass_gpus.clear();
        accumulator_index = 0;
      } else {
        accumulator_index++;
      }
    } else if (curr_accum_render_state) {
      prev_accum_render_state = nullptr;
    } else {
      prev_accum_render_state = nullptr;
      accumulator_index = 0;
    }
    active_accum_render_state = curr_accum_render_state;

    RENDER_LOG() << "Drawing mark " << i
                 << (active_accum_render_state ? " with accum" : "");

    gpu_index = 0;
    for (auto gpu_id : usedGpus) {
      auto& gpu_data = global_context_.getGpuData(gpu_id);
      auto const& device_context = gpu_data.getDeviceContext();
      DeviceContext::ContextGuard ctx_guard(&device_context, false);

      if (prev_accum_render_state) {
        prev_accum_render_state->postRender(gpu_id);
      }

      if (accumulator_index == 0 && active_accum_render_state) {
        active_accum_render_state->preRender(gpu_id, ctx.getWidth(), ctx.getHeight());
      }

      auto gl_context = OpenGLContext::getGLFromDevice(device_context);
      CHECK(gl_context != nullptr);

      auto framebuffer = gpu_data.getRenderFramebuffer();

      RUNTIME_EX_ASSERT(framebuffer != nullptr,
                        "QueryRenderer " + std::string(ctx.getRenderSession()) +
                            ": The framebuffer is not initialized for gpu " +
                            std::to_string(gpu_id) + ". Cannot render.");

      if (i == 0) {
        framebuffer->setHitTest(do_hit_test);
        device_context.getCommandExecutor().setRenderArea(
            0, 0, ctx.getWidth(), ctx.getHeight());
      }

      framebuffer->bind();

      if (i == 0 || usedGpus.size() > 1 || ctx.isLeafRender()) {
        // clear framebuffer on first pass thru or on every pass if there are more than 1
        // gpus or doing a leaf render (the compositor/aggregator will handle the
        // composite after every pass, and therefore the render framebuffer should be
        // cleared every pass)
        gl_context->clearAttachmentsToZero();
      }

      // TODO(croot): only draw geom on this gpu if the geom is configured to use
      // this gpu
      if (ctx.drawMark(i, device_context, *framebuffer->getFramebuffer())) {
        pass_gpus.insert(gpu_id);

        if (perPassGpuCB) {
          perPassGpuCB(gpu_data.getDeviceContext(),
                       *framebuffer,
                       ctx,
                       gpu_index++,
                       active_accum_render_state,
                       accumulator_index);
        }
      }
    }

    if (!active_accum_render_state) {
      if (passCompleteCB) {
        passCompleteCB(usedGpus, pass_gpus, ctx, pass_index++, nullptr);
      }
      pass_gpus.clear();
    }
  }

  if (active_accum_render_state) {
    // finish the accumulation by running the blending pass
    if (passCompleteCB) {
      passCompleteCB(usedGpus, pass_gpus, ctx, pass_index++, active_accum_render_state);
    }
    pass_gpus.clear();

    for (auto gpu_id : usedGpus) {
      auto& gpu_data = global_context_.getGpuData(gpu_id);
      DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), false);
      active_accum_render_state->postRender(gpu_id);
    }
  }
}

// private method called by renderToPng()
void QueryRenderer::render(QueryRendererContext& ctx,
                           const std::set<GpuId>& usedGpus) const {
  RENDER_LOG_SCOPE_P(usedGpus);
  try {
    // update everything marked dirty before rendering
    ctx.updateSceneGraph();

    global_context_.prepareRenderTargets(ctx, usedGpus);

    int num_gpus_to_render = usedGpus.size();
    auto is_multisampled = global_context_.getNumSamples() > 1;

    if (num_gpus_to_render) {
      if (num_gpus_to_render == 1) {
        // Single gpu, no compositor
        const auto gpu_id = *usedGpus.begin();
        auto& gpu_data = global_context_.getGpuData(gpu_id);
        auto const& device_context = gpu_data.getDeviceContext();
        auto render_fbo = gpu_data.getRenderFramebuffer();
        if (ctx.doHitTest()) {
          ctx.hit_test_buffers_->createPbo(gpu_id);
        }
        CHECK(render_fbo);
        QueryRenderer::renderPasses(ctx,
                                    {gpu_id},
                                    nullptr,
                                    [&device_context, render_fbo, &ctx](
                                        const std::set<GpuId>&,
                                        const std::set<GpuId>&,
                                        const QueryRendererContext&,
                                        int,
                                        ScaleAccumRenderState* scale_accum_render_state) {
                                      if (scale_accum_render_state) {
                                        ctx.getGlobalContext().getAccumRenderer().render(
                                            *scale_accum_render_state,
                                            device_context,
                                            *render_fbo,
                                            ctx.getWidth(),
                                            ctx.getHeight());
                                      }
                                    });

        auto aa_fbo = runAntialiasingPass(ctx, gpu_data, *render_fbo);
        if (ctx.doHitTest()) {
          ctx.hit_test_buffers_->updateFromFramebuffer(is_multisampled ? *aa_fbo
                                                                       : *render_fbo);
        }
      } else {
        const auto compositor_gpu_id = global_context_.getCompositorGpuId();
        auto& comp_gpu_data = global_context_.getGpuData(compositor_gpu_id);
        if (ctx.doHitTest()) {
          ctx.hit_test_buffers_->createPbo(compositor_gpu_id);
        }
        auto compositor = global_context_.getMultiGpuCompositor();
        compositor->render(ctx, usedGpus);
        auto& comp_fbo = compositor->getFramebuffer();
        auto* aa_fbo = runAntialiasingPass(ctx, comp_gpu_data, comp_fbo);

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

QueryFramebuffer* QueryRenderer::runAntialiasingPass(const QueryRendererContext& ctx,
                                                     RootPerGpuData& gpu_data,
                                                     QueryFramebuffer& source_fbo) const {
  RENDER_LOG_SCOPE_P(gpu_data.getGpuId());

  auto output_fbo = gpu_data.getAntiAliasingFramebuffer();
  CHECK(output_fbo);

  // TODO(scb): just pass width/height into here?
  const auto width = ctx.getWidth();
  const auto height = ctx.getHeight();
  global_context_.getSMAAPass().runPass(width,
                                        height,
                                        gpu_data.getGpuId(),
                                        gpu_data.getCommandList(),
                                        source_fbo.getFramebuffer(),
                                        output_fbo->getFramebuffer());

  // If multi-sampling (color), blit the single sample ID buffers into the target
  if (source_fbo.getNumSamples() > 1) {
    CHECK_EQ(output_fbo->getNumSamples(), 1u);
    source_fbo.copyToFramebuffer(*output_fbo, 0, 0, width, height, false, true, false);
  }
  return output_fbo;
}

namespace {

std::vector<std::byte> get_concatenated_color_sample_buffers(
    const RootPerGpuData* gpuData,
    QueryFramebuffer& rndrFbo,
    SeparateMultiSamplesPass& separateMultiSamplesPass,
    int width,
    int height) {
  auto gpu_id = gpuData->getGpuId();
  RENDER_LOG_SCOPE_P(gpu_id);
  auto num_samples = rndrFbo.getNumSamples();
  CHECK_GT(num_samples, 1u);

  CHECK_LE(width, (int)rndrFbo.getWidth());
  CHECK_LE(height, (int)rndrFbo.getHeight());
  auto gfx_framebuffer = rndrFbo.getFramebuffer();
  separateMultiSamplesPass.runPass(gpu_id, gpuData->getCommandList(), gfx_framebuffer);

  auto& separate_ms_textures = separateMultiSamplesPass.getTextures(gpuData->getGpuId());
  CHECK_EQ(separate_ms_textures.size(), num_samples);

  std::vector<std::byte> concatenated_pixels(width * height * 4 * num_samples);

  // fetch textures and copy to output
  for (uint32_t i = 0; i < num_samples; i++) {
    // validate texture format
    CHECK(separate_ms_textures[i]->getPixelFormat() == PixelFormat::kRGBA8);

    // fetch texture to its area in the buffer
    uint8_t* sample_pixels =
        reinterpret_cast<uint8_t*>(concatenated_pixels.data()) + (width * height * 4 * i);
    size_t buf_size = width * height * 4;
    separate_ms_textures[i]->getPixels(
        width, height, PixelFormat::kRGBA8, sample_pixels, buf_size);
  }

  // this contains all the sample images, one after the other
  return concatenated_pixels;
}

//
//
// Raw data render (Distributed rendering support)
//
//
auto render_raw_pass_complete_single(RootPerGpuData* perGpuData,
                                     QueryFramebuffer* aaFbo,
                                     const DeviceContext* deviceContext,
                                     RawRenderData* rawDataRtn,
                                     QueryFramebuffer* renderFbo,
                                     QueryFramebuffer** finalIdFbo) {
  return [perGpuData, aaFbo, deviceContext, rawDataRtn, renderFbo, finalIdFbo](
             const std::set<GpuId>& renderUsedGpus,
             const std::set<GpuId>& passUsedGpus,
             const QueryRendererContext& render_context,
             int passCnt,
             ScaleAccumRenderState* scale_accum_render_state) mutable {
    auto width = render_context.getWidth();
    auto height = render_context.getHeight();
    if (passUsedGpus.size()) {
      renderFbo->bind();
      CHECK(passUsedGpus.size() == 1);

      auto do_hit_test = render_context.doHitTest();

      IdBufferTuple id_buffers;

      if (scale_accum_render_state) {
        // Loop over the accumulator texture array and copy the raw pixel
        // data into the linear cpu buffer (size = num_tex * width * height)
        auto& textures =
            scale_accum_render_state->getTextureArrayRef(deviceContext->getGpuId());

        CHECK(textures.size());
        auto tx_width = textures[0]->getWidth();
        auto tx_height = textures[0]->getHeight();
        CHECK_LE(width, tx_width);
        CHECK_LE(height, tx_height);
        auto tx_area = tx_width * tx_height;

        std::vector<uint32_t> accumTextureData(tx_area * textures.size());
        uint32_t* raw_data_ptr = &accumTextureData[0];
        for (size_t i = 0; i < textures.size(); ++i, raw_data_ptr += tx_area) {
          CHECK_EQ(textures[i]->getWidth(), tx_width);
          CHECK_LE(textures[i]->getHeight(), tx_height);
          textures[i]->getPixels(
              PixelFormat::kR32UI, raw_data_ptr, sizeof(uint32_t) * tx_width * tx_height);
        }

        if (do_hit_test) {
          if (renderFbo->getNumSamples() > 1) {
            renderFbo->copyToFramebuffer(*aaFbo, 0, 0, width, height, false);
            id_buffers = aaFbo->readIdBuffers(width, height);
            *finalIdFbo = aaFbo;
          } else {
            id_buffers = renderFbo->readIdBuffers(width, height);
          }
        }

        rawDataRtn->addAccumulationRenderPass(passCnt,
                                              width,
                                              height,
                                              tx_width,
                                              tx_height,
                                              textures.size(),
                                              accumTextureData,
                                              id_buffers);
      } else {
        if (renderFbo->getNumSamples() > 1) {
          // Multi-sampling on

          if (do_hit_test) {
            renderFbo->copyToFramebuffer(*aaFbo, 0, 0, width, height, false, true, false);
            id_buffers = aaFbo->readIdBuffers(width, height);
            *finalIdFbo = aaFbo;
          }
          auto pixels = get_concatenated_color_sample_buffers(
              perGpuData,
              *renderFbo,
              *render_context.getGlobalContext().getSeparateMultiSamplesPass(),
              width,
              height);

          rawDataRtn->addColorRenderPass(
              passCnt, width, height, 4, renderFbo->getNumSamples(), pixels, id_buffers);
        } else {
          // Multi-sampling off

          if (do_hit_test) {
            id_buffers = renderFbo->readIdBuffers(width, height);
          }

          auto pixels = renderFbo->readColorBuffer(0, 0, width, height);

          rawDataRtn->addColorRenderPass(
              passCnt, width, height, 4, 1, pixels, id_buffers);
        }
      }
      deviceContext->clearAttachmentsToZero();
    } else {
      rawDataRtn->addEmptyRenderPass(passCnt, width, height);
    }
  };
}

auto render_raw_pass_complete_multi(RootPerGpuData* compGpuData,
                                    RawRenderData* rawDataRtn,
                                    QueryFramebuffer* aaFbo,
                                    QueryRenderCompositor* compositor) {
  return [compGpuData, rawDataRtn, aaFbo, compositor](
             const std::set<GpuId>& renderUsedGpus,
             const std::set<GpuId>& passUsedGpus,
             const QueryRendererContext& render_context,
             int pass_index,
             ScaleAccumRenderState* scale_accum_render_state) {
    if (passUsedGpus.size()) {
      const auto& device_context = compositor->getDeviceContext();
      DeviceContext::ContextGuard ctx_guard(&device_context, false);

      auto& comp_fbo = compositor->getFramebuffer();
      comp_fbo.bind();

      auto width = render_context.getWidth();
      auto height = render_context.getHeight();
      auto do_hit_test = render_context.doHitTest();

      IdBufferTuple id_buffers;
      if (scale_accum_render_state) {
        // copy accumulation buffers
        auto tex_array = compositor->getAccumulationTextureArrayPtr();
        auto tx_width = tex_array->getWidth();
        auto tx_height = tex_array->getHeight();
        auto tx_depth = tex_array->getDepth();
        CHECK_LE(width, tx_width);
        CHECK_LE(height, tx_height);
        std::vector<uint32_t> tex_array_data(tx_width * tx_height * tx_depth);
        auto buffer_size = tx_width * tx_height * tx_depth * sizeof(uint32_t);
        tex_array->getPixels(PixelFormat::kR32UI, &tex_array_data[0], buffer_size);

        if (do_hit_test) {
          if (comp_fbo.getNumSamples() > 1) {
            // BLIT the IDs to the single-sample AA FBO
            comp_fbo.copyToFramebuffer(*aaFbo, 0, 0, width, height, false, true, false);
            // and read them from there
            id_buffers = aaFbo->readIdBuffers(width, height);
          } else {
            // read directly from the compositor FBO
            id_buffers = comp_fbo.readIdBuffers(width, height);
          }
        }

        rawDataRtn->addAccumulationRenderPass(pass_index,
                                              width,
                                              height,
                                              tx_width,
                                              tx_height,
                                              tx_depth,
                                              tex_array_data,
                                              id_buffers);
      } else {
        if (comp_fbo.getNumSamples() > 1) {
          // Multi-sampling on

          if (do_hit_test) {
            // BLIT the single-sample IDs to the AA FBO
            comp_fbo.copyToFramebuffer(*aaFbo, 0, 0, width, height, false, true, false);
            // then read them
            id_buffers = aaFbo->readIdBuffers(width, height);
          }

          auto pixels = get_concatenated_color_sample_buffers(
              compGpuData,
              comp_fbo,
              *render_context.getGlobalContext().getSeparateMultiSamplesPass(),
              width,
              height);

          rawDataRtn->addColorRenderPass(
              pass_index, width, height, 4, comp_fbo.getNumSamples(), pixels, id_buffers);
        } else {
          // Multi-sampling off

          if (do_hit_test) {
            id_buffers = comp_fbo.readIdBuffers(width, height);
          }

          auto pixels = comp_fbo.readColorBuffer(0, 0, width, height);

          rawDataRtn->addColorRenderPass(
              pass_index, width, height, 4, 1, pixels, id_buffers);
        }
      }
      device_context.clearAttachmentsToZero();
    }
  };
}

}  // namespace

// Distributed rendering
RawRenderData QueryRenderer::renderRawData(QueryRendererContext& ctx) const {
  RENDER_LOG_SCOPE();
  try {
    // update everything marked dirty before rendering
    ctx.updateSceneGraph();

    auto width = ctx.getWidth();
    auto height = ctx.getHeight();
    auto used_gpus = ctx.getUsedGpus();

    global_context_.prepareRenderTargets(ctx, used_gpus);

    // if this method is called from the aggregator, that means a distributed composite
    // will eventually be executed (see logic in the render callback lambda at the head of
    // LeafAggregator::render() -
    // https://github.com/omnisci/omniscidb-internal/blob/v5.3.0/Distributed/ee/LeafAggregator.cpp#L826),
    // so there's no need to do do asynchronous transfers of id buffers here.
    // TODO(croot): this is a bit ugly as it's removed from the the control logic in
    // LeafAggregator::render. There may be a better way to control this. One such way is
    // an execution policy for this method, which to start could be a simple bool
    // argument.
    const auto use_pbos = ctx.doHitTest() && !ctx.isAggregatorRender();

    RawRenderData raw_data_rtn(width, height);

    int num_gpus_to_render = used_gpus.size();
    if (num_gpus_to_render) {
      QueryFramebuffer* final_id_fbo = nullptr;

      if (num_gpus_to_render == 1) {
        // Single Gpu - no compositor
        // Setup everything and call renderPasses directly
        auto gpu_id = *used_gpus.begin();
        auto& gpu_data = global_context_.getGpuData(gpu_id);
        const auto& device_context = gpu_data.getDeviceContext();

        auto render_fbo = gpu_data.getRenderFramebuffer();
        auto aa_fbo = gpu_data.getAntiAliasingFramebuffer();

        // default to this unless changed
        final_id_fbo = render_fbo;

        if (use_pbos) {
          ctx.hit_test_buffers_->createPbo(gpu_id);
        }

        QueryRenderer::renderPasses(ctx,
                                    {gpu_id},
                                    nullptr,  // no gpu callback
                                    render_raw_pass_complete_single(&gpu_data,
                                                                    aa_fbo,
                                                                    &device_context,
                                                                    &raw_data_rtn,
                                                                    render_fbo,
                                                                    &final_id_fbo));
      } else {
        // multi-gpu, need to composite
        // Pass everything to the compositor, which will handle the call
        // to renderPasses
        auto compositor_gpu_id = global_context_.getCompositorGpuId();
        auto& comp_gpu_data = global_context_.getGpuData(compositor_gpu_id);

        if (use_pbos) {
          ctx.hit_test_buffers_->createPbo(compositor_gpu_id);
        }

        auto compositor = global_context_.getMultiGpuCompositor();
        CHECK(compositor);

        auto aa_fbo = comp_gpu_data.getAntiAliasingFramebuffer();

        compositor->render(ctx,
                           used_gpus,
                           render_raw_pass_complete_multi(
                               &comp_gpu_data, &raw_data_rtn, aa_fbo, compositor));

        final_id_fbo = &compositor->getFramebuffer();
        if (final_id_fbo->getNumSamples() > 1) {
          // NOTE: any blitting to the aa_fbo would have been done in the
          // render_raw_pass_complete_...() method
          // But we still need to set the fbo to the aa_fbo so pbo copy source is set
          // appropriately.
          final_id_fbo = aa_fbo;
        }

        CHECK(final_id_fbo->getNumSamples() == 1);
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

PngData QueryRenderer::renderToPng(QueryRendererContext& ctx,
                                   int compressionLevel) const {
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
        auto compositor = global_context_.getMultiGpuCompositor();
        CHECK(compositor);
        const auto& device_context = compositor->getDeviceContext();
        auto& comp_gpu_data = global_context_.getGpuData(device_context.getGpuId());
        RENDER_LOG() << "Reading color buffer from compositor's gpu "
                     << device_context.getGpuId();

        DeviceContext::ContextGuard ctx_guard(&device_context, true);

        auto aa_fbo = comp_gpu_data.getAntiAliasingFramebuffer();
        if (aa_fbo) {
          RENDER_LOG() << "using global antialiasing framebuffer";
          aa_fbo->bind();
          pixels = aa_fbo->readColorBuffer(0, 0, width, height);
        } else {
          RENDER_LOG() << "reading directly from compositor's framebuffer";
          pixels = compositor->getFramebuffer().readColorBuffer(0, 0, width, height);
        }
      } else {
        auto& gpu_data = global_context_.getGpuData(*used_gpus.begin());
        const auto& deviceContext = gpu_data.getDeviceContext();
        auto aa_fbo = gpu_data.getAntiAliasingFramebuffer();
        if (!aa_fbo) {
          aa_fbo = gpu_data.getRenderFramebuffer();
        }

        DeviceContext::ContextGuard ctx_guard(&deviceContext, true);

        aa_fbo->bind();
        pixels = aa_fbo->readColorBuffer(0, 0, width, height);
      }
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
    return PngData(width, height, pixels, compressionLevel);
  } catch (...) {
    // TODO(scb): Clearing the context seems heavy handed but this is how it was
    // previously handled. Is this required?
    ctx.clear();
    std::rethrow_exception(std::current_exception());
  }
}

PngData QueryRenderer::compositeRenderDataToPng(QueryRendererContext& ctx,
                                                const std::vector<RawRenderData>& buffers,
                                                int compressionLevel) const {
  RENDER_LOG_SCOPE();
  try {
    // BE-3915
    // this should never be the case, but tolerate it just in case
    // @TODO remove this if proven impossible
    if (buffers.empty()) {
      if (ctx.doHitTest()) {
        ctx.hit_test_buffers_->resetCpuCache();
      }
      return PngData(ctx.getWidth(), ctx.getHeight());
    }

    auto width = buffers[0].width;
    auto height = buffers[0].height;

    // update everything marked dirty before rendering
    // TODO(scb): Why are we calling update during a composite pass???
    ctx.updateSceneGraph();

    std::vector<std::byte> pixels;

    auto dist_compositor = global_context_.getDistributedCompositor(ctx);
    const auto& device_context = dist_compositor->getDeviceContext();

    // determine max number of pixel samples in the buffers
    // and validate that all buffers with pixel data (those
    // where num_pixel_channels > 0) have the same num_pixel_samples
    int max_num_pixel_samples = 0;
    int last_num_pixel_samples = -1;
    for (const auto& buffer : buffers) {
      for (const auto& pass_data : buffer.raw_pass_data) {
        const auto& this_num_pixel_channels = pass_data.second.num_pixel_channels;
        if (this_num_pixel_channels > 0) {
          const auto& this_num_pixel_samples = pass_data.second.num_pixel_samples;
          max_num_pixel_samples = std::max(max_num_pixel_samples, this_num_pixel_samples);
          if (last_num_pixel_samples < 0) {
            last_num_pixel_samples = this_num_pixel_samples;
          } else {
            CHECK_EQ(this_num_pixel_samples, last_num_pixel_samples);
          }
        }
      }
    }

    // TODO(scb): Clean up framebuffer size management
    auto gpu_id = device_context.getGpuId();
    global_context_.prepareRenderTargets(ctx, std::set<GpuId>{gpu_id});
    if (ctx.doHitTest()) {
      ctx.hit_test_buffers_->createPbo({device_context.getGpuId()}, width, height);
    }

    auto& gpu_data = global_context_.getGpuData(device_context.getGpuId());

    DeviceContext::ContextGuard ctx_guard(&device_context,
                                          false);  // TODO(scb): deactivate?

    // get the FBO the compositor is rendering into
    auto fbo = dist_compositor->getFramebufferPtr();
    CHECK(fbo);
    CHECK(fbo->getNumSamples() == 1 || fbo->getNumSamples() == 4);

    // render the image
    dist_compositor->render(ctx, buffers);

    // do final SMAA and BLIT to single-sample target
    auto aa_fbo = runAntialiasingPass(ctx, gpu_data, *fbo);
    if (fbo->getNumSamples() > 1) {
      fbo = aa_fbo;
    }

    // fetch IDs
    if (ctx.doHitTest()) {
      ctx.hit_test_buffers_->updateFromFramebuffer(*fbo);
    }

    // now fetch the color buffer
    pixels = fbo->readColorBuffer(0, 0, width, height);

    // mark the host row id/table id caches as dirty
    ctx.hit_test_buffers_->setCpuCacheDirty();

    if (!ctx.getViewRenderOptions().premultiplied_alpha) {
      unpremultiply_pixels(
          width, height, reinterpret_cast<unsigned char*>(pixels.data()));
    }
    return PngData(width, height, pixels, compressionLevel);
  } catch (...) {
    // TODO(scb): Clearing the context seems heavy handed but this is how it was
    // previously handled. Is this required?
    ctx.clear();
    std::rethrow_exception(std::current_exception());
  }
}

void QueryRenderer::applyProjectionTransforms(QueryRendererContext& ctx) const {
  // TODO(adb): for now, we will just apply a transform to each data table for each mark.
  // In the future, we will need to be smarter about not applying the same transform
  // twice. In the distant future, we will also need to be smarter about dealing with the
  // case where two marks with different projections reference the same data (not allowed,
  // for now)
  for (auto const& mark : ctx.mark_configs_) {
    if (mark->hasProjection()) {
      const auto data_ptr = mark->getDataPtr();
      CHECK(data_ptr);
      const auto proj_ptr = mark->getProjection();
      CHECK(proj_ptr);
// TODO(adb): support spatial projections w/ cuda. We error out here because we can easily
// catch the exception and gracefully stop the Render request.
#ifdef HAVE_CUDA
      proj_ptr->applyProjectionTransformToData(
          data_ptr, *ctx.getDataMgr(), global_context_, mark->getCoordProps());
#else
      THROW_RUNTIME_EX(
          "Spatial projection currently not supported in CUDA-disabled builds.");
#endif  // HAVE_CUDA
    }
  }
}

}  // namespace QueryRenderer
