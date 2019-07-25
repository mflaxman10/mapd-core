#include <GfxDriver/Drivers/GL/OpenGLContext.h>

#include "Interop/Types.h"

#include "Data/QueryDataTable.h"
#include "Marks/BaseMark.h"
#include "Projections/Projection.h"
#include "QueryRenderer.h"
#include "QueryRendererContext.h"
#include "Rendering/DistributedRenderBufferCompositor.h"
#include "Rendering/HitTestBuffers.h"
#include "Rendering/QueryFramebuffer.h"
#include "Rendering/QueryRenderCompositor.h"
#include "RootCache.h"
#include "Scales/BaseScale.h"
#include "Utils/ProfUtils.h"
#include "VegaParser.h"

using namespace gl;

namespace QueryRenderer {

using ::GfxDriver::DeviceContext;
using ::GfxDriver::DeviceContextShPtr;
using ::GfxDriver::PixelFormat;
using ::GfxDriver::GL::OpenGLContext;

QueryRenderer::QueryRenderer(CudaMgr_Namespace::CudaMgr* cudaMgr,
                             const RenderSession* renderSession,
                             RootCache& qrmGpuCache,
                             GfxDriver::ShaderManager& shaderMgr,
                             const bool doHitTest,
                             const bool doDepthTest) noexcept
    : ctx_(std::make_unique<QueryRendererContext>(cudaMgr,
                                                  renderSession,
                                                  qrmGpuCache,
                                                  shaderMgr,
                                                  doHitTest,
                                                  doDepthTest)) {}

QueryRenderer::~QueryRenderer() {
  clearAll();
}

void QueryRenderer::clearAll(bool preserveDimensions /*=false*/) {
  // Some GPU Resources (e.g. line buffer pools) require QueryRendererContext objects that
  // are cleared in `ctx_->_clear()`. Therefore, we clear our GPU resources first before
  // clearing the QRC related information.

  // clear our gpu resources
  ctx_->hit_test_buffers_->releasePbo();
  releaseLineOrPolyBuffers();

  ctx_->clear(preserveDimensions);
}

void QueryRenderer::resizeFramebuffers(int width, int height) {
  auto& qrm_root_cache = ctx_->getRootGpuCache();
  auto& qrm_root_per_gpu_data = qrm_root_cache.getRootPerGpuData();

  // for EGL compositing to work, the compositor needs to be
  // resized first

  // get the iterator to the compositor gpu first

  auto compositor = qrm_root_cache.getCompositorPtr();
  auto dist_compositor =
      (ctx_->isAggregatorRender()
           ? &qrm_root_cache.getDistributedCompositor(ctx_->getShaderManager())
           : nullptr);
  // TODO(scb) explicit api for gpu count / multi-gpu bool?
  if (qrm_root_per_gpu_data.size() > 1) {
    auto const gpu_data = qrm_root_cache.getGpuData(qrm_root_cache.getCompositorGpuId());
    CHECK(gpu_data);

    DeviceContext::ContextGuard ctx_guard(&gpu_data->getDeviceContext(), false);
    gpu_data->resize(width, height, compositor, dist_compositor);

    // resize the non-compositor gpu framebuffers last
    // but make sure to pass empty compositors to the
    // resize function
    for (auto& gpu_data_itr : qrm_root_per_gpu_data) {
      if (gpu_data_itr->getGpuId() != gpu_data->getGpuId()) {
        ctx_guard.activate(&gpu_data_itr->getDeviceContext());
        gpu_data_itr->resize(width, height, nullptr, nullptr);
      }
    }
  } else {
    for (auto& gpu_data_itr : qrm_root_per_gpu_data) {
      DeviceContext::ContextGuard ctx_guard(&gpu_data_itr->getDeviceContext(), false);
      gpu_data_itr->resize(width, height, compositor, dist_compositor);
    }
  }
}

void QueryRenderer::initFromJSON(const std::string& configJSON, bool forceUpdate) {
  VegaParser parser(*ctx_);
  parser.parse(configJSON, forceUpdate);

  setWidthHeight(ctx_->getWidth(), ctx_->getHeight());

  // now update the data
  ctx_->updateConfigGpuResources();

  // now update the pbo, if it is active, to ensure it is in alignment
  // with the used gpus after configuration.. this must be done
  // after the gpu resources update above.
  ctx_->hit_test_buffers_->validatePbo();

  ctx_->postJSONUpdate();
}

void QueryRenderer::setWidthHeight(size_t width, size_t height) {
  RUNTIME_EX_ASSERT(
      width >= 0 && height >= 0,
      std::string(ctx_->getRenderSession()) + ": Cannot set a negative width/height.");

  ctx_->setWidthHeight(width, height);
  resizeFramebuffers(width, height);

  if (ctx_->doHitTest()) {
    ctx_->hit_test_buffers_->resize(width, height);
  }
}

void QueryRenderer::setJSONConfig(const std::string& configJSON, bool forceUpdate) {
  try {
    initFromJSON(configJSON, forceUpdate);
  } catch (...) {
    clearAll();
    std::rethrow_exception(std::current_exception());
  }
}

void QueryRenderer::setQueryExecutionParams(
    Executor* executor,
    QueryParseCB parseFunc,
    QueryExecCB execFunc,
    std::shared_ptr<RenderQueryExecuteTimer>& renderTimer,
    const int16_t nodeIdx) {
  ctx_->executor_ = executor;
  ctx_->parse_func_ = parseFunc;
  ctx_->exec_func_ = execFunc;
  ctx_->render_timer_ = renderTimer;

  CHECK(nodeIdx >= QueryRenderManager::NON_DISTRIBUTED_NODE_IDX &&
        nodeIdx <= QueryRenderManager::AGGREGATOR_NODE_IDX);
  ctx_->node_index_ = nodeIdx;
}

void QueryRenderer::unsetQueryExecutionParams() {
  ctx_->executor_ = nullptr;
  ctx_->exec_func_ = nullptr;
  ctx_->render_timer_ = nullptr;
  ctx_->node_index_ = -1;

  releaseLineOrPolyBuffers();

  // TODO(croot): We could add a method to RowSetMemoryOwner to clear out everything
  // but the data needed for string dictionary proxies and clear out that data
  // here. RowSetMemoryOwner objects are being held onto by BaseQueryDataTableSQLJSON
  // objects to handle dictionary string id lookups later on, so there's no need
  // for the other data anymore
}

void QueryRenderer::releaseLineOrPolyBuffers() {
  // first tell all the data tables to release their shared ptrs to any
  // line/poly buffers, so that they are then ONLY owned by their pools
  for (auto data : ctx_->data_table_map_) {
    auto line_data = std::dynamic_pointer_cast<SqlQueryLineDataTableJSON>(data);
    if (line_data) {
      line_data->_cleanupGpuResources();
    } else {
      auto poly_data = std::dynamic_pointer_cast<SqlQueryPolyDataTableJSON>(data);
      if (poly_data) {
        poly_data->_cleanupGpuResources();
      }
    }
  }

  // then actually inactivate the buffer resources via their pools
  // and forget the buffer pointers completely
  auto& qrm_per_gpu_data = ctx_->getRootGpuCache().getRootPerGpuData();
  for (auto& gpu_data : qrm_per_gpu_data) {
    DeviceContext::ContextGuard ctx_guard(&gpu_data->getDeviceContext(), false);
    gpu_data->releaseLineAndPolyBuffers();
  }
}

void write_debug_png_file(size_t width,
                          size_t height,
                          QueryFramebuffer* srcFbo,
                          QueryFramebuffer* outputFbo,
                          int index,
                          GpuId gpuId) {
  // CROOT test/debug code
  std::shared_ptr<unsigned char> pixels;
  srcFbo->blitToFramebuffer(*outputFbo, 0, 0, width, height, true, false, false);
  pixels = outputFbo->readColorBuffer(0, 0, width, height);
  PngData png_data(width, height, pixels);
  png_data.writeToFile("render_" + std::to_string(index) + "_" + std::to_string(gpuId) +
                       ".png");
}

void QueryRenderer::renderPasses(const QueryRendererContext& ctx,
                                 const std::set<GpuId>& usedGpus,
                                 PerPassGpuCBFunc perPassGpuCB,
                                 PassCompleteCBFunc passCompleteCB) {
  ScaleShPtr active_accum_scale, prev_accum_scale, curr_accum_scale;
  int accumulator_cnt = 0;
  int pass_cnt = 0;
  int gpu_cnt = 0;
  auto width = ctx.getWidth();
  auto height = ctx.getHeight();
  auto do_hit_test = ctx.doHitTest();
  auto do_depth_test = ctx.doDepthTest();
  auto const& root_cache = ctx.getRootGpuCache();
  std::set<GpuId> pass_gpus;

  // FIXME(scb): Replace all Scale with ScaleAccumRender throughout
  for (size_t i = 0; i < ctx.mark_configs_.size(); ++i) {
    curr_accum_scale = ctx.mark_configs_[i]->getAccumulatorScale();
    if (active_accum_scale) {
      if (active_accum_scale != curr_accum_scale) {
        if (passCompleteCB) {
          passCompleteCB(usedGpus,
                         pass_gpus,
                         width,
                         height,
                         do_hit_test,
                         do_depth_test,
                         pass_cnt++,
                         active_accum_scale->getAccumRender());
        }
        prev_accum_scale = active_accum_scale;
        pass_gpus.clear();
        accumulator_cnt = 0;
      } else {
        accumulator_cnt++;
      }
    } else if (curr_accum_scale) {
      prev_accum_scale = nullptr;
    } else {
      prev_accum_scale = nullptr;
      accumulator_cnt = 0;
    }
    active_accum_scale = curr_accum_scale;

    gpu_cnt = 0;
    for (auto gpu_id : usedGpus) {
      auto const gpu_data = root_cache.getGpuData(gpu_id);
      CHECK(gpu_data);
      auto const& device_context = gpu_data->getDeviceContext();
      DeviceContext::ContextGuard ctx_guard(&device_context, false);

      if (prev_accum_scale) {
        prev_accum_scale->getAccumRender()->postRender(gpu_id);
      }

      if (accumulator_cnt == 0 && active_accum_scale) {
        active_accum_scale->getAccumRender()->preRender(gpu_id);
      }

      auto gl_context = OpenGLContext::getGLFromDevice(device_context);
      CHECK(gl_context != nullptr);

      auto framebuffer = gpu_data->getRenderFramebuffer();

      RUNTIME_EX_ASSERT(framebuffer != nullptr,
                        "QueryRenderer " + std::string(ctx.getRenderSession()) +
                            ": The framebuffer is not initialized for gpu " +
                            std::to_string(gpu_id) + ". Cannot render.");

      // need to set the hit test / depth test before the bindToDeviceContext()
      // TODO(scb) - This is pipeline state
      if (i == 0) {
        framebuffer->setHitTest(do_hit_test);
        framebuffer->setDepthTest(do_depth_test);

        // TODO(croot): enable a push/pop state stack for the DeviceContext state...
        gl_context->enable(GL_BLEND);
        gl_context->setEnabled(
            GL_MULTISAMPLE,
            !active_accum_scale);  // multi-sample only when not accumulating
        gl_context->setBlendEquation(GL_FUNC_ADD);
        gl_context->setBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

        gl_context->disable(GL_DEPTH_TEST);

        gl_context->setViewport(0, 0, ctx.getWidth(), ctx.getHeight());
        gl_context->setClearColor(0, 0, 0, 0);
      }

      framebuffer->bind();

      if (i == 0 || usedGpus.size() > 1 || ctx.isLeafRender()) {
        // clear framebuffer on first pass thru or on every pass if there are more than 1
        // gpus or doing a leaf render (the compositor/aggregator will handle the
        // composite after every pass, and therefore the render framebuffer should be
        // cleared every pass)
        gl_context->clearAll();
      }

      // TODO(croot): only draw geom on this gpu if the geom is configured to use
      // this gpu
      if (ctx.drawMark(*ctx.mark_configs_[i], device_context)) {
        pass_gpus.insert(gpu_id);
      }

      if (perPassGpuCB) {
        perPassGpuCB(gpu_data->getDeviceContext(),
                     *framebuffer,
                     width,
                     height,
                     do_hit_test,
                     do_depth_test,
                     gpu_cnt++,
                     active_accum_scale ? active_accum_scale->getAccumRender() : nullptr,
                     accumulator_cnt);
      }
    }

    if (!active_accum_scale) {
      if (passCompleteCB) {
        passCompleteCB(usedGpus,
                       pass_gpus,
                       width,
                       height,
                       do_hit_test,
                       do_depth_test,
                       pass_cnt++,
                       nullptr);
      }
      pass_gpus.clear();
    }
  }

  if (active_accum_scale) {
    // finish the accumulation by running the blending pass
    if (passCompleteCB) {
      passCompleteCB(usedGpus,
                     pass_gpus,
                     width,
                     height,
                     do_hit_test,
                     do_depth_test,
                     pass_cnt++,
                     active_accum_scale->getAccumRender());
    }
    pass_gpus.clear();

    for (auto gpu_id : usedGpus) {
      auto const gpu_data = root_cache.getGpuData(gpu_id);
      CHECK(gpu_data);
      DeviceContext::ContextGuard ctx_guard(&gpu_data->getDeviceContext(), false);
      active_accum_scale->getAccumRender()->postRender(gpu_id);
    }
  }
}

// private method called by renderToPng()
void QueryRenderer::render(const std::set<GpuId>& usedGpus) {
  try {
    // update everything marked dirty before rendering
    ctx_->update();

    if (ctx_->doHitTest()) {
      ctx_->hit_test_buffers_->createPbo(usedGpus);
    }

    int num_gpus_to_render = usedGpus.size();
    if (num_gpus_to_render) {
      if (num_gpus_to_render == 1) {
        // Single gpu, no compositor
        auto const gpu_data = ctx_->getRootGpuCache().getGpuData(*usedGpus.begin());
        CHECK(gpu_data);
        auto const& device_context = gpu_data->getDeviceContext();
        auto used_fbo = gpu_data->getRenderFramebuffer();
        CHECK(used_fbo);
        QueryRenderer::renderPasses(
            *ctx_,
            {gpu_data->getGpuId()},
            nullptr,
            [&device_context, used_fbo](const std::set<GpuId>&,
                                        const std::set<GpuId>&,
                                        size_t,
                                        size_t,
                                        bool,
                                        bool,
                                        int,
                                        ScaleAccumRender* accumRenderer) {
              if (accumRenderer) {
                accumRenderer->render(device_context, *used_fbo);
              }
            });

        auto aa_fbo = runAntialiasingPass(gpu_data, *used_fbo);
        if (used_fbo->getNumSamples() > 1) {
          used_fbo = aa_fbo;
        }

        if (ctx_->doHitTest()) {
          ctx_->hit_test_buffers_->updateFromFramebuffer(*used_fbo);
        }
      } else {
        auto& qrm_root_cache = ctx_->getRootGpuCache();
        auto const comp_gpu_data =
            qrm_root_cache.getGpuData(qrm_root_cache.getCompositorGpuId());
        CHECK(comp_gpu_data);
        auto compositor = qrm_root_cache.getCompositorPtr();
        CHECK(compositor);

        auto used_fbo = compositor->render(*ctx_, usedGpus);
        auto aa_fbo = runAntialiasingPass(comp_gpu_data, *used_fbo);
        if (used_fbo->getNumSamples() > 1) {
          used_fbo = aa_fbo;
        }

        if (ctx_->doHitTest()) {
          ctx_->hit_test_buffers_->updateFromFramebuffer(*used_fbo);
        }
      }

      ctx_->hit_test_buffers_->setCpuCacheDirty();
    }
  } catch (...) {
    clearAll();
    std::rethrow_exception(std::current_exception());
  }
}

QueryFramebuffer* QueryRenderer::runAntialiasingPass(RootPerGpuData* gpuData,
                                                     QueryFramebuffer& rndrFbo) {
  auto aa_pass = gpuData->getSMAAPassPtr();
  auto output_fbo = gpuData->getAntiAliasingFramebuffer();
  CHECK(aa_pass && output_fbo);

  auto in_fbo = rndrFbo.getFramebuffer();
  auto out_fbo = output_fbo->getFramebuffer();
  const auto width = ctx_->getWidth();
  const auto height = ctx_->getHeight();
  aa_pass->runPass(width, height, gpuData->getDeviceContext(), in_fbo, out_fbo);

  // TODO(croot): should this be in QueryRenderSMAAPass::runPass?
  if (rndrFbo.getNumSamples() > 1) {
    CHECK_EQ(output_fbo->getNumSamples(), 1u);
    // only need to blit the id buffers
    rndrFbo.blitToFramebuffer(*output_fbo, 0, 0, width, height, false, true, false);
  }
  return output_fbo;
}

namespace {

std::shared_ptr<uint8_t> get_concatenated_color_sample_buffers(
    const RootPerGpuData* gpuData,
    QueryFramebuffer& rndrFbo,
    int width,
    int height) {
  auto num_samples = rndrFbo.getNumSamples();
  CHECK_GT(num_samples, 1u);

  auto aa_pass = gpuData->getSMAAPassPtr();
  CHECK(aa_pass);
  auto gl_context = OpenGLContext::getGLFromDevice(gpuData->getDeviceContext());
  CHECK(gl_context->getGpuId() == gpuData->getGpuId());

  CHECK_LE(width, (int)rndrFbo.getWidth());
  CHECK_LE(height, (int)rndrFbo.getHeight());
  auto gfx_framebuffer = rndrFbo.getFramebuffer();
  aa_pass->runSeparateMSPass(width, height, gl_context, gfx_framebuffer);

  auto separate_ms_textures = aa_pass->getSeparateMSTextures();
  CHECK_EQ(separate_ms_textures.size(), num_samples);

  std::shared_ptr<uint8_t> concatenated_pixels(
      new unsigned char[width * height * 4 * num_samples],
      std::default_delete<uint8_t[]>());

  // fetch textures and copy to output
  for (uint32_t i = 0; i < num_samples; i++) {
    // validate texture format
    CHECK(separate_ms_textures[i]->getPixelFormat() == PixelFormat::kRGBA8);

    // fetch texture to its area in the buffer
    uint8_t* sample_pixels = concatenated_pixels.get() + (width * height * 4 * i);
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
             size_t width,
             size_t height,
             bool doHitTest,
             bool doDepthTest,
             int passCnt,
             ScaleAccumRender* accumRenderer) mutable {
    if (passUsedGpus.size()) {
      renderFbo->bind();
      CHECK(passUsedGpus.size() == 1);

      QueryFramebuffer::IdBufferTuple id_buffers;

      if (accumRenderer) {
        // Loop over the accumulator texture array and copy the raw pixel
        // data into the linear cpu buffer (size = num_tex * width * height)
        auto& textures = accumRenderer->getTextureArrayRef(deviceContext->getGpuId());

        CHECK(textures.size());
        auto tx_width = textures[0]->getWidth();
        auto tx_height = textures[0]->getHeight();
        CHECK(width <= tx_width && height <= tx_height)
            << width << " > " << tx_width << " or " << height << " > " << tx_height;
        auto tx_area = tx_width * tx_height;

        std::vector<uint32_t> accumTextureData(tx_area * textures.size());
        uint32_t* raw_data_ptr = &accumTextureData[0];
        for (size_t i = 0; i < textures.size(); ++i, raw_data_ptr += tx_area) {
          CHECK(textures[i]->getWidth() == tx_width &&
                textures[i]->getHeight() <= tx_height)
              << i << ": " << textures[i]->getWidth() << " != " << tx_width << " or "
              << textures[i]->getHeight() << " != " << tx_height;
          textures[i]->getPixels(
              PixelFormat::kR32UI, raw_data_ptr, sizeof(uint32_t) * tx_width * tx_height);
        }

        if (doHitTest) {
          if (renderFbo->getNumSamples() > 1) {
            renderFbo->blitToFramebuffer(*aaFbo, 0, 0, width, height, false);
            id_buffers = aaFbo->readIdBuffers(width, height);
            *finalIdFbo = aaFbo;
          } else {
            id_buffers = renderFbo->readIdBuffers(width, height);
          }
        }

        // TODO(scb): replace individual id buffers with IdBufferTuple
        rawDataRtn->addAccumulationRenderPass(passCnt,
                                              width,
                                              height,
                                              tx_width,
                                              tx_height,
                                              textures.size(),
                                              accumTextureData,
                                              std::get<0>(id_buffers),
                                              std::get<1>(id_buffers),
                                              std::get<2>(id_buffers));
      } else {
        if (renderFbo->getNumSamples() > 1) {
          //
          // AA on
          //

          // get IDs
          if (doHitTest) {
            renderFbo->blitToFramebuffer(*aaFbo, 0, 0, width, height, false, true, false);
            id_buffers = aaFbo->readIdBuffers(width, height);
            *finalIdFbo = aaFbo;
          }

          // get color
          auto pixels = get_concatenated_color_sample_buffers(
              perGpuData, *renderFbo, width, height);

          // add pass
          // TODO(scb): replace individual id buffers with IdBufferTuple
          rawDataRtn->addColorRenderPass(passCnt,
                                         width,
                                         height,
                                         4,
                                         renderFbo->getNumSamples(),
                                         pixels,
                                         std::get<0>(id_buffers),
                                         std::get<1>(id_buffers),
                                         std::get<2>(id_buffers));
        } else {
          //
          // AA off
          //

          // get IDs
          if (doHitTest) {
            id_buffers = renderFbo->readIdBuffers(width, height);
          }

          // get color
          auto pixels = renderFbo->readColorBuffer(0, 0, width, height);

          // add pass
          // TODO(scb): replace individual id buffers with IdBufferTuple
          rawDataRtn->addColorRenderPass(passCnt,
                                         width,
                                         height,
                                         4,
                                         1,
                                         pixels,
                                         std::get<0>(id_buffers),
                                         std::get<1>(id_buffers),
                                         std::get<2>(id_buffers));
        }
      }
      deviceContext->setClearColor(0, 0, 0, 0);
      deviceContext->clearAll();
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
             size_t width,
             size_t height,
             bool doHitTest,
             bool doDepthTest,
             int pass_cnt,
             ScaleAccumRender* accumRenderer) {
    if (passUsedGpus.size()) {
      const auto& device_context = compositor->getDeviceContext();
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&device_context, false);

      auto comp_fbo = compositor->getFramebuffer();
      comp_fbo->bind();

      QueryFramebuffer::IdBufferTuple id_buffers;
      if (accumRenderer) {
        // copy accumulation buffers
        auto tex_array = compositor->getAccumulationTextureArrayPtr();
        auto tx_width = tex_array->getWidth();
        auto tx_height = tex_array->getHeight();
        auto tx_depth = tex_array->getDepth();
        CHECK(width <= tx_width && height <= tx_height)
            << width << " > " << tx_width << " or " << height << " > " << tx_height;
        std::vector<uint32_t> tex_array_data(tx_width * tx_height * tx_depth);
        auto buffer_size = tx_width * tx_height * tx_depth * sizeof(uint32_t);
        tex_array->getPixels(PixelFormat::kR32UI, &tex_array_data[0], buffer_size);

        if (doHitTest) {
          if (comp_fbo->getNumSamples() > 1) {
            // BLIT the IDs to the single-sample AA FBO
            comp_fbo->blitToFramebuffer(*aaFbo, 0, 0, width, height, false, true, false);
            // and read them from there
            id_buffers = aaFbo->readIdBuffers(width, height);
          } else {
            // read directly from the compositor FBO
            id_buffers = comp_fbo->readIdBuffers(width, height);
          }
        }

        // TODO(scb): replace individual id buffers with IdBufferTuple
        rawDataRtn->addAccumulationRenderPass(pass_cnt,
                                              width,
                                              height,
                                              tx_width,
                                              tx_height,
                                              tx_depth,
                                              tex_array_data,
                                              std::get<0>(id_buffers),
                                              std::get<1>(id_buffers),
                                              std::get<2>(id_buffers));
      } else {
        if (comp_fbo->getNumSamples() > 1) {  // AA on
          // get IDs
          if (doHitTest) {
            // BLIT the single-sample IDs to the AA FBO
            comp_fbo->blitToFramebuffer(*aaFbo, 0, 0, width, height, false, true, false);
            // then read them
            id_buffers = aaFbo->readIdBuffers(width, height);
          }

          // get color
          auto pixels = get_concatenated_color_sample_buffers(
              compGpuData, *comp_fbo, width, height);

          // add pass
          // TODO(scb): replace individual id buffers with IdBufferTuple
          rawDataRtn->addColorRenderPass(pass_cnt,
                                         width,
                                         height,
                                         4,
                                         comp_fbo->getNumSamples(),
                                         pixels,
                                         std::get<0>(id_buffers),
                                         std::get<1>(id_buffers),
                                         std::get<2>(id_buffers));
        } else {  // AA off
          // get IDs
          if (doHitTest) {
            id_buffers = comp_fbo->readIdBuffers(width, height);
          }

          // get color
          auto pixels = comp_fbo->readColorBuffer(0, 0, width, height);

          // add pass
          // TODO(scb): replace individual id buffers in the with IdBufferTuple
          rawDataRtn->addColorRenderPass(pass_cnt,
                                         width,
                                         height,
                                         4,
                                         1,
                                         pixels,
                                         std::get<0>(id_buffers),
                                         std::get<1>(id_buffers),
                                         std::get<2>(id_buffers));
        }
      }
      device_context.setClearColor(0, 0, 0, 0);
      device_context.clearAll();
    }
  };
}

}  // namespace

RawRenderData QueryRenderer::renderRawData() {
  try {
    // update everything marked dirty before rendering
    ctx_->update();

    auto used_gpus = ctx_->getUsedGpus();
    if (ctx_->doHitTest()) {
      ctx_->hit_test_buffers_->createPbo(used_gpus);
    }

    RawRenderData raw_data_rtn(ctx_->getWidth(), ctx_->getHeight());

    int num_gpus_to_render = used_gpus.size();
    if (num_gpus_to_render) {
      QueryFramebuffer* final_id_fbo = nullptr;

      if (num_gpus_to_render == 1) {
        // Single Gpu - no compositor
        // Setup everything and call renderPasses directly
        auto gpu_id = *used_gpus.begin();
        auto const gpu_data = ctx_->getRootGpuCache().getGpuData(gpu_id);
        const auto& device_context = gpu_data->getDeviceContext();

        auto render_fbo = gpu_data->getRenderFramebuffer();
        auto aa_fbo = gpu_data->getAntiAliasingFramebuffer();

        // default to this unless changed
        final_id_fbo = render_fbo;

        QueryRenderer::renderPasses(*ctx_,
                                    {gpu_id},
                                    nullptr,  // no gpu callback
                                    render_raw_pass_complete_single(gpu_data,
                                                                    aa_fbo,
                                                                    &device_context,
                                                                    &raw_data_rtn,
                                                                    render_fbo,
                                                                    &final_id_fbo));
      } else {
        // multi-gpu, need to composite
        // Pass everything to the compositor, which will handle the call
        // to renderPasses
        auto& qrm_root_cache = ctx_->getRootGpuCache();
        auto comp_gpu_data =
            qrm_root_cache.getGpuData(qrm_root_cache.getCompositorGpuId());
        auto compositor = qrm_root_cache.getCompositorPtr();
        CHECK(compositor);

        auto aa_fbo = comp_gpu_data->getAntiAliasingFramebuffer();

        final_id_fbo =
            compositor->render(*ctx_,
                               used_gpus,
                               nullptr,
                               render_raw_pass_complete_multi(
                                   comp_gpu_data, &raw_data_rtn, aa_fbo, compositor));

        if (final_id_fbo->getNumSamples() > 1) {
          if (ctx_->doHitTest()) {
            // only need to blit the id buffers
            DeviceContext::ContextGuard ctx_guard(&final_id_fbo->getDeviceContext(),
                                                  false);
            final_id_fbo->blitToFramebuffer(
                *aa_fbo, 0, 0, ctx_->getWidth(), ctx_->getHeight(), false, true, false);
          }
          final_id_fbo = aa_fbo;
        }

        CHECK(final_id_fbo->getNumSamples() == 1);
      }

      if (final_id_fbo && ctx_->doHitTest()) {
        ctx_->hit_test_buffers_->updateFromFramebuffer(*final_id_fbo);
      }

      ctx_->hit_test_buffers_->setCpuCacheDirty();
    }
    return raw_data_rtn;
  } catch (...) {
    clearAll();
    std::rethrow_exception(std::current_exception());
  }
}

PngData QueryRenderer::renderToPng(int compressionLevel) {
  RUNTIME_EX_ASSERT(compressionLevel >= -1 && compressionLevel <= 9,
                    "QueryRenderer " + std::string(ctx_->getRenderSession()) +
                        ": Invalid compression level " +
                        std::to_string(compressionLevel) + ". It must be a " +
                        "value between 0 (no zlib compression) to 9 (most zlib "
                        "compression), or -1 (use default).");

  auto used_gpus = ctx_->getUsedGpus();
  render(used_gpus);

  try {
    int width = ctx_->getWidth();
    int height = ctx_->getHeight();
    std::shared_ptr<unsigned char> pixels = nullptr;

    // TODO(scb): should we ever be able to even get here if numGpus < 1?
    int num_gpus = used_gpus.size();
    if (num_gpus) {
      if (num_gpus > 1) {
        auto& qrm_root_cache = ctx_->getRootGpuCache();
        auto compositor = qrm_root_cache.getCompositorPtr();
        CHECK(compositor);
        const auto& device_context = compositor->getDeviceContext();
        auto comp_gpu_data = qrm_root_cache.getGpuData(device_context.getGpuId());
        CHECK(comp_gpu_data);

        DeviceContext::ContextGuard ctx_guard(&device_context, true);

        auto aa_fbo = comp_gpu_data->getAntiAliasingFramebuffer();
        if (aa_fbo) {
          aa_fbo->bind();
          pixels = aa_fbo->readColorBuffer(0, 0, width, height);
        } else {
          pixels = compositor->readColorBuffer(0, 0, width, height);
        }
      } else {
        auto per_gpu_data = ctx_->getRootGpuCache().getGpuData(*used_gpus.begin());
        CHECK(per_gpu_data);
        const auto& deviceContext = per_gpu_data->getDeviceContext();
        auto aa_fbo = per_gpu_data->getAntiAliasingFramebuffer();
        if (!aa_fbo) {
          aa_fbo = per_gpu_data->getRenderFramebuffer();
        }

        DeviceContext::ContextGuard ctx_guard(&deviceContext, true);

        aa_fbo->bind();
        pixels = aa_fbo->readColorBuffer(0, 0, width, height);
      }
    } else if (width > 0 && height > 0) {
      pixels.reset(new unsigned char[width * height * 4],
                   std::default_delete<unsigned char[]>());
      std::memset(pixels.get(), 0, width * height * 4 * sizeof(unsigned char));

      if (ctx_->doHitTest()) {
        ctx_->hit_test_buffers_->resetCpuCache();
      }
    }
    return PngData(width, height, pixels, compressionLevel);
  } catch (...) {
    clearAll();
    std::rethrow_exception(std::current_exception());
  }
}

PngData QueryRenderer::compositeRenderDataToPng(const std::vector<RawRenderData>& buffers,
                                                int compressionLevel) {
  RUNTIME_EX_ASSERT(compressionLevel >= -1 && compressionLevel <= 9,
                    "QueryRenderer " + std::string(ctx_->getRenderSession()) +
                        ": Invalid compression level " +
                        std::to_string(compressionLevel) + ". It must be a " +
                        "value between 0 (no zlib compression) to 9 (most zlib "
                        "compression), or -1 (use default).");

  try {
    // update everything marked dirty before rendering
    ctx_->update();

    std::shared_ptr<unsigned char> pixels = nullptr;
    auto& qrm_root_cache = ctx_->getRootGpuCache();
    auto& dist_compositor =
        qrm_root_cache.getDistributedCompositor(ctx_->getShaderManager());
    const auto& device_context = dist_compositor.getDeviceContext();

    size_t width = ctx_->getWidth();
    size_t height = ctx_->getHeight();
    if (buffers.size()) {
      width = buffers[0].width;
      height = buffers[0].height;
    }

    // determine max number of pixel samples in the buffers
    // and validate that all buffers with pixel data (those
    // where numPixelChannels > 0) have the same numPixelSamples
    int max_num_pixel_samples = 0;
    int last_num_pixel_samples = -1;
    for (const auto& buffer : buffers) {
      for (const auto& pass_data : buffer.passData) {
        const auto& this_num_pixel_channels = pass_data.second.numPixelChannels;
        if (this_num_pixel_channels > 0) {
          const auto& this_num_pixel_samples = pass_data.second.numPixelSamples;
          max_num_pixel_samples = std::max(max_num_pixel_samples, this_num_pixel_samples);
          if (last_num_pixel_samples < 0) {
            last_num_pixel_samples = this_num_pixel_samples;
          } else {
            CHECK_EQ(this_num_pixel_samples, last_num_pixel_samples);
          }
        }
      }
    }

    setWidthHeight(width, height);
    if (ctx_->doHitTest()) {
      ctx_->hit_test_buffers_->createPbo({device_context.getGpuId()}, width, height);
    }

    if (width > 0 && height > 0) {
      if (buffers.size()) {
        auto const gpu_data =
            ctx_->getRootGpuCache().getGpuData(device_context.getGpuId());
        CHECK(gpu_data);

        DeviceContext::ContextGuard ctx_guard(&device_context,
                                              false);  // TODO(scb): deactivate?

        // get the FBO the compositor is rendering into
        auto fbo = dist_compositor.getFramebufferPtr();
        CHECK(fbo);
        CHECK(fbo->getNumSamples() == 1 || fbo->getNumSamples() == 4);

        // render the image
        dist_compositor.render(*ctx_, buffers);

        // do final SMAA and BLIT to single-sample target
        auto aa_fbo = runAntialiasingPass(gpu_data, *fbo);
        if (fbo->getNumSamples() > 1) {
          fbo = aa_fbo;
        }

        // fetch IDs
        if (ctx_->doHitTest()) {
          ctx_->hit_test_buffers_->updateFromFramebuffer(*fbo);
        }

        // now fetch the color buffer
        pixels = fbo->readColorBuffer(0, 0, width, height);

        // mark the host row id/table id caches as dirty
        ctx_->hit_test_buffers_->setCpuCacheDirty();
      } else {
        pixels.reset(new unsigned char[width * height * 4],
                     std::default_delete<unsigned char[]>());
        std::memset(pixels.get(), 0, width * height * 4 * sizeof(unsigned char));
        if (ctx_->doHitTest()) {
          ctx_->hit_test_buffers_->resetCpuCache();
        }
      }
    }

    return PngData(width, height, pixels, compressionLevel);
  } catch (...) {
    clearAll();
    std::rethrow_exception(std::current_exception());
  }
}

HitInfo QueryRenderer::getIdAt(size_t x, size_t y, size_t pixelRadius) {
  try {
    return ctx_->hit_test_buffers_->getIdAt(x, y, pixelRadius);
  } catch (...) {
    clearAll();
    std::rethrow_exception(std::current_exception());
  }
}

std::string QueryRenderer::getVegaTableNameFromIndex(const int8_t dataId) const {
  if (dataId < 0 || static_cast<size_t>(dataId) >= ctx_->data_table_map_.size()) {
    return "";
  }

  return ctx_->data_table_map_[dataId]->getName();
}

QueryDataTableBaseType QueryRenderer::getVegaTableTypeWithTableId(
    const TableId tableId) const {
  RUNTIME_EX_ASSERT(tableId != QueryResultCache::emptyTableId,
                    "TableId " + std::to_string(tableId) + " is not a valid table id.");

  // TODO(croot): improve the performance here with a different data structure
  // for the data objects that is query-able by table id?
  // I don't expect the number of tables in a vega to be very many, so just iterating
  // over them all shouldn't be a big deal for now.
  QueryDataTableBaseType base_type = QueryDataTableBaseType::UNSUPPORTED;
  std::for_each(
      ctx_->data_table_map_.begin(),
      ctx_->data_table_map_.end(),
      [&](const auto& dataTablePtr) {
        auto sql_table = std::dynamic_pointer_cast<BaseQueryDataTableSQL>(dataTablePtr);
        if (sql_table && sql_table->getPrimaryTableId() == tableId) {
          auto base_table = std::dynamic_pointer_cast<BaseQueryDataTable>(dataTablePtr);
          CHECK(base_table);
          if (base_type == QueryDataTableBaseType::UNSUPPORTED) {
            base_type = base_table->getBaseType();
          } else {
            RUNTIME_EX_ASSERT(base_table->getBaseType() == base_type,
                              std::string(ctx_->getRenderSession()) +
                                  ": There is more than 1 table in the vega with the "
                                  "same table id, but the tables have "
                                  "differing table types. Cannot distinguish the table "
                                  "type for table id " +
                                  std::to_string(tableId));
          }
        }
      });

  RUNTIME_EX_ASSERT(base_type != QueryDataTableBaseType::UNSUPPORTED,
                    std::string(ctx_->getRenderSession()) + ": The table id " +
                        std::to_string(tableId) +
                        " is not used by any of the vega tables.");

  return base_type;
}

void QueryRenderer::applyProjectionTransforms() const {
  // TODO(adb): for now, we will just apply a transform to each data table for each mark.
  // In the future, we will need to be smarter about not applying the same transform
  // twice. In the distant future, we will also need to be smarter about dealing with the
  // case where two marks with different projections reference the same data (not allowed,
  // for now)

  for (auto const& mark : ctx_->mark_configs_) {
    if (mark->hasProjection()) {
      const auto data_ptr = mark->getDataPtr();
      CHECK(data_ptr);
      const auto proj_ptr = mark->getProjection();
      CHECK(proj_ptr);
// TODO(adb): support spatial projections w/ cuda. We error out here because we can easily
// catch the exception and gracefully stop the Render request.
#ifdef HAVE_CUDA
      proj_ptr->applyProjectionTransformToData(
          data_ptr, ctx_->getCudaMgr(), ctx_->getRootGpuCache(), mark->getCoordProps());
#else
      THROW_RUNTIME_EX(
          "Spatial projection currently not supported in CUDA-disabled builds.");
#endif  // HAVE_CUDA
    }
  }
}

size_t QueryRenderer::getNumTotalMarks() const {
  return ctx_->getNumTotalMarks();
}

size_t QueryRenderer::getNumAggRenderableMarks() const {
  return ctx_->getNumAggRenderableMarks();
}

size_t QueryRenderer::getNumSoloAggRenderableMarks() const {
  return ctx_->getNumSoloAggRenderableMarks();
}

AggDataMap QueryRenderer::getAggDataMapAndClearOpp() const {
  return ctx_->getAggDataMapAndClearOpp();
}

void QueryRenderer::setAggDataMap(const AggDataMap& mergedData) {
  ctx_->setAggDataMap(mergedData,
                      QueryRendererContext::DistribDataAggMode::kPostAggregation);
}

std::string QueryRenderer::serializeToVega() const {
  return ctx_->serializeToVega();
}

}  // namespace QueryRenderer
