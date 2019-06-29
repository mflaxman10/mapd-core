#include <GfxDriver/Drivers/GL/OpenGLContext.h>

#include "Interop/Types.h"

#include "Data/QueryDataTable.h"
#include "Marks/BaseMark.h"
#include "Projections/Projection.h"
#include "QueryRenderer.h"
#include "QueryRendererContext.h"
#include "Rendering/DistributedRenderBufferCompositor.h"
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

using Array2df = ::GfxDriver::Objects::Array2d<float>;

static Array2df createGaussianKernel(int kernelSize, float stddev = 1.0) {
  // NOTE: it is reasonable to create the gaussian kernel as a 2D
  // array for getIdAt() since we are only using the gaussian values
  // for sums and not as coefficients. If the latter, like in performing
  // a gaussian blur in image processing, then we'd want to take advantage
  // of the fact that the gaussian kernel is seperable:
  // See:
  // https://en.wikipedia.org/wiki/Gaussian_blur
  // and
  // https://en.wikipedia.org/wiki/Separable_filter
  assert(kernelSize > 0 && kernelSize % 2 == 1);

  Array2df kernel(kernelSize, kernelSize);

  std::unique_ptr<float[]> kernel1d(new float[kernelSize]);
  int i, j;
  float stddevsq2x = 2.0 * stddev * stddev;

  // NOTE: kernel size will always be odd
  int half_kernel_size = kernelSize / 2;
  for (i = -half_kernel_size, j = 0; i <= half_kernel_size; ++i, ++j) {
    kernel1d[j] =
        std::pow(M_E, -float(i * i) / stddevsq2x) / std::sqrt(M_PI * stddevsq2x);
  }

  for (i = 0; i < kernelSize; ++i) {
    for (j = 0; j < kernelSize; ++j) {
      kernel[i][j] = kernel1d[i] * kernel1d[j];
    }
  }

  return kernel;
}

static bool idCounterCompare(const std::pair<unsigned int, float>& a,
                             const std::pair<unsigned int, float>& b) {
  return (a.second < b.second);
}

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
                                                  doDepthTest))
    , pboGpu_(GfxDriver::NullDeviceId)
    , idPixelsDirty_(false) {}

QueryRenderer::~QueryRenderer() {
  clearAll_();
}

void QueryRenderer::clearAll_(bool preserveDimensions /*=false*/) {
  // Some GPU Resources (e.g. line buffer pools) require QueryRendererContext objects that
  // are cleared in `ctx_->_clear()`. Therefore, we clear our GPU resources first before
  // clearing the QRC related information.

  // clear our gpu resources
  releasePbo_();
  releaseLineOrPolyBuffers_();

  ctx_->clear_(preserveDimensions);
}

void QueryRenderer::resizeFramebuffers_(int width, int height) {
  auto& qrm_root_cache = ctx_->getRootGpuCache();
  auto& qrm_root_per_gpu_data = qrm_root_cache.getRootPerGpuData();

  // for EGL compositing to work, the compositor needs to be
  // resized first
  // We're keeping this logic for the other window manager
  // libraries (i.e. GLX) as it will work there too.

  // get the iterator to the compositor gpu first

  auto compositor = qrm_root_cache.getCompositorPtr();
  auto dist_compositor =
      (ctx_->isAggregatorRender()
           ? &qrm_root_cache.getDistributedCompositor(ctx_->getShaderManager())
           : nullptr);
  if (qrm_root_per_gpu_data.size() > 1) {
    auto gpu_data_itr = qrm_root_per_gpu_data.begin();
    gpu_data_itr = qrm_root_per_gpu_data.find(qrm_root_cache.getCompositorGpuId());
    CHECK(gpu_data_itr != qrm_root_per_gpu_data.end());
    auto& per_gpu_data = *gpu_data_itr;

    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&per_gpu_data->getDeviceContext(),
                                                       false);
    per_gpu_data->resize(width, height, compositor, dist_compositor);

    // resize the non-compositor gpu framebuffers last
    // but make sure to pass empty compositors to the
    // resize function
    compositor = nullptr;
    dist_compositor = nullptr;
    for (auto& gpu_data_itr : qrm_root_per_gpu_data) {
      if (gpu_data_itr->getGpuId() != per_gpu_data->getGpuId()) {
        ctx_guard.activate(&gpu_data_itr->getDeviceContext());
        gpu_data_itr->resize(width, height, compositor, dist_compositor);
      }
    }
  } else {
    for (auto& gpu_data_itr : qrm_root_per_gpu_data) {
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(
          &gpu_data_itr->getDeviceContext(), false);
      gpu_data_itr->resize(width, height, compositor, dist_compositor);
    }
  }
}

void QueryRenderer::initFromJSON_(const std::string& configJSON, bool forceUpdate) {
  VegaParser parser(*ctx_);
  parser.parse(configJSON, forceUpdate);

  setWidthHeight(ctx_->getWidth(), ctx_->getHeight());

  // now update the data
  ctx_->updateConfigGpuResources_();

  // now update the pbo, if it is active, to ensure it is in alignment
  // with the used gpus after configuration.. this must be donw
  // after the gpu resources update above.
  updatePbo_();

  ctx_->postJSONUpdate_();
}

void QueryRenderer::setWidthHeight(size_t width, size_t height) {
  RUNTIME_EX_ASSERT(
      width >= 0 && height >= 0,
      std::string(ctx_->getRenderSession()) + ": Cannot set a negative width/height.");

  ctx_->setWidthHeight_(width, height);
  resizeFramebuffers_(width, height);

  if (ctx_->doHitTest()) {
    // resize the cpu-bound pixels that store the ids per-pixel
    if (!id1APixels_) {
      id1APixels_.reset(new Array2dui(width, height));
    } else {
      id1APixels_->resize(width, height);
    }

    if (!id1BPixels_) {
      id1BPixels_.reset(new Array2dui(width, height));
    } else {
      id1BPixels_->resize(width, height);
    }

    if (!id2Pixels_) {
      id2Pixels_.reset(new Array2di(width, height));
    } else {
      id2Pixels_->resize(width, height);
    }

    if (pbo1A_) {
      CHECK(pbo2_);
      auto& qrm_per_gpu_data = ctx_->getRootGpuCache().getRootPerGpuData();
      auto itr = qrm_per_gpu_data.find(pboGpu_);
      CHECK(itr != qrm_per_gpu_data.end());

      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&(*itr)->getDeviceContext(),
                                                         false);
      pbo1A_->resize(width, height);
      if (pbo1B_) {
        pbo1B_->resize(width, height);
      }
      pbo2_->resize(width, height);
    }
  }
}

void QueryRenderer::setJSONConfig(const std::string& configJSON, bool forceUpdate) {
  try {
    initFromJSON_(configJSON, forceUpdate);
  } catch (...) {
    clearAll_();
    std::rethrow_exception(std::current_exception());
  }
}

void QueryRenderer::updateResultsPostQuery(Executor* executor) {
  try {
    // now update the query result buffers
    ctx_->executor_ = executor;
  } catch (...) {
    clearAll_();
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
  ctx_->parseFunc_ = parseFunc;
  ctx_->execFunc_ = execFunc;
  ctx_->renderTimer_ = renderTimer;

  CHECK(nodeIdx >= QueryRenderManager::NON_DISTRIBUTED_NODE_IDX &&
        nodeIdx <= QueryRenderManager::AGGREGATOR_NODE_IDX);
  ctx_->nodeIdx_ = nodeIdx;
}

void QueryRenderer::unsetQueryExecutionParams() {
  ctx_->executor_ = nullptr;
  ctx_->execFunc_ = nullptr;
  ctx_->renderTimer_ = nullptr;
  ctx_->nodeIdx_ = -1;

  releaseLineOrPolyBuffers_();

  // TODO(croot): We could add a method to RowSetMemoryOwner to clear out everything
  // but the data needed for string dictionary proxies and clear out that data
  // here. RowSetMemoryOwner objects are being held onto by BaseQueryDataTableSQLJSON
  // objects to handle dictionary string id lookups later on, so there's no need
  // for the other data anymore
}

void QueryRenderer::update_() {
  ctx_->update_();
}

void QueryRenderer::createPbo_(const std::set<GpuId>& usedGpus,
                               int width,
                               int height,
                               bool makeContextInactive) {
  CHECK(!pbo1A_ && !pbo1B_ && !pbo2_);

  auto gpu_itr = usedGpus.begin();
  if (gpu_itr != usedGpus.end()) {
    auto& qrm_root_cache = ctx_->getRootGpuCache();
    auto& qrm_root_per_gpu_data = qrm_root_cache.getRootPerGpuData();
    auto per_gpu_data_itr = qrm_root_per_gpu_data.find(*gpu_itr);
    CHECK(per_gpu_data_itr != qrm_root_per_gpu_data.end());

    if (usedGpus.size() > 1) {
      per_gpu_data_itr = qrm_root_per_gpu_data.find(qrm_root_cache.getCompositorGpuId());
      CHECK(per_gpu_data_itr != qrm_root_per_gpu_data.end());
    }
    auto& per_gpu_data = *per_gpu_data_itr;

    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&per_gpu_data->getDeviceContext(),
                                                       makeContextInactive);

    auto width_to_use = (width < 0 ? ctx_->getWidth() : width);
    auto height_to_use = (height < 0 ? ctx_->getHeight() : height);
    pbo1Awk_ = per_gpu_data->getInactiveRowIdMapPbo(width_to_use, height_to_use);
    pbo1A_ = pbo1Awk_.lock();
    pbo1Bwk_ = per_gpu_data->getInactiveRowIdMapPbo(width_to_use, height_to_use);
    pbo1B_ = pbo1Bwk_.lock();
    pbo2wk_ = per_gpu_data->getInactiveTableIdMapPbo(width_to_use, height_to_use);
    pbo2_ = pbo2wk_.lock();

    pboGpu_ = per_gpu_data->getGpuId();
  }
}

void QueryRenderer::releasePbo_(bool makeContextInactive) {
  if (pbo1A_ || pbo1B_ || pbo2_) {
    auto& qrm_per_gpu_data = ctx_->getRootGpuCache().getRootPerGpuData();

    auto itr = qrm_per_gpu_data.find(pboGpu_);
    CHECK(itr != qrm_per_gpu_data.end())
        << "Couldn't find gpu data for gpuid: " << pboGpu_ << ". Can't release pb";

    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&(*itr)->getDeviceContext(),
                                                       makeContextInactive);

    if (pbo1A_) {
      pbo1A_ = nullptr;
      (*itr)->setRowIdMapPboInactive(pbo1Awk_);
    }

    if (pbo1B_) {
      pbo1B_ = nullptr;
      (*itr)->setRowIdMapPboInactive(pbo1Bwk_);
    }

    if (pbo2_) {
      pbo2_ = nullptr;
      (*itr)->setTableIdMapPboInactive(pbo2wk_);
    }

    pboGpu_ = GfxDriver::NullDeviceId;
  }
}

void QueryRenderer::updatePbo_() {
  if (pbo1A_ || pbo1B_ || pbo2_) {
    auto gpu_ids = ctx_->getUsedGpus();

    bool should_delete_pbo =
        (!gpu_ids.size() || (gpu_ids.size() == 1 && pboGpu_ != *gpu_ids.begin()));
    if (!should_delete_pbo && gpu_ids.size() > 1) {
      auto& qrm_root_cache = ctx_->getRootGpuCache();
      auto& qrm_root_per_gpu_data = qrm_root_cache.getRootPerGpuData();
      auto per_gpu_data = qrm_root_per_gpu_data.find(pboGpu_);
      CHECK(per_gpu_data != qrm_root_per_gpu_data.end());
      if (qrm_root_cache.getCompositorGpuId() != pboGpu_) {
        should_delete_pbo = true;
      }
    }

    if (should_delete_pbo) {
      releasePbo_();
    }
  }
}

void QueryRenderer::releaseLineOrPolyBuffers_() {
  // first tell all the data tables to release their shared ptrs to any
  // line/poly buffers, so that they are then ONLY owned by their pools
  for (auto data : ctx_->dataTableMap_) {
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
  for (auto& data : qrm_per_gpu_data) {
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&data->getDeviceContext(), false);
    data->releaseLineAndPolyBuffers();
  }
}

void QueryRenderer::renderPasses(const RootPerGpuDataMap& qrmRootPerGpuData,
                                 const QueryRendererContext& ctx,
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
  std::set<GpuId> pass_gpus;

  // FIXME(scb): Replace all Scale with ScaleAccumRender throughout
  for (size_t i = 0; i < ctx.markConfigs_.size(); ++i) {
    curr_accum_scale = ctx.markConfigs_[i]->getAccumulatorScale();
    if (active_accum_scale) {
      if (active_accum_scale != curr_accum_scale) {
        // finish the accumulation by running the blending pass
        // accumulationPassCompleteCB(scalePtr);
        if (passCompleteCB) {
          passCompleteCB(usedGpus,
                         pass_gpus,
                         width,
                         height,
                         do_hit_test,
                         do_depth_test,
                         pass_cnt++,
                         active_accum_scale);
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
      auto per_gpu_data_itr = qrmRootPerGpuData.find(gpu_id);
      CHECK(per_gpu_data_itr != qrmRootPerGpuData.end());
      auto& per_gpu_data = *per_gpu_data_itr;
      auto const& device_context = per_gpu_data->getDeviceContext();
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&device_context, false);

      if (prev_accum_scale) {
        prev_accum_scale->getAccumRender()->postRender(gpu_id);
      }

      if (accumulator_cnt == 0 && active_accum_scale) {
        active_accum_scale->getAccumRender()->preRender(gpu_id);
      }

      auto gl_context = OpenGLContext::getGLFromDevice(device_context);
      CHECK(gl_context != nullptr);

      auto framebuffer = per_gpu_data->getRenderFramebuffer();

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
      if (ctx.drawMark(*ctx.markConfigs_[i], device_context)) {
        pass_gpus.insert(gpu_id);
      }

#if 0
      // CROOT test/debug code
      std::shared_ptr<unsigned char> pixels;
      auto output_fbo = (*itr)->getAntiAliasingFramebuffer();
      framebuffer->blitToFramebuffer(*output_fbo, 0, 0, width, height, true, false, false);
      pixels = output_fbo->readColorBuffer(0, 0, width, height);
      PngData png_data(width, height, pixels);
      png_data.writeToFile("render_" + std::to_string(i) + "_" + std::to_string(gpu_id) + ".png");
#endif

      if (perPassGpuCB) {
        perPassGpuCB(per_gpu_data->getDeviceContext(),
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
                       active_accum_scale);
      }
      pass_gpus.clear();
    }

    // NOTE: We're not swapping buffers because we're using pbuffers
  }

  if (active_accum_scale) {
    // finish the accumulation by running the blending pass
    // accumulationPassCompleteCB(scalePtr)
    if (passCompleteCB) {
      passCompleteCB(usedGpus,
                     pass_gpus,
                     width,
                     height,
                     do_hit_test,
                     do_depth_test,
                     pass_cnt++,
                     active_accum_scale);
    }
    pass_gpus.clear();

    for (auto gpu_id : usedGpus) {
      auto per_gpu_data_itr = qrmRootPerGpuData.find(gpu_id);
      CHECK(per_gpu_data_itr != qrmRootPerGpuData.end());
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(
          &(*per_gpu_data_itr)->getDeviceContext(), false);
      active_accum_scale->getAccumRender()->postRender(gpu_id);
    }
  }
}

void QueryRenderer::render(bool inactivateDeviceOnThread) {
  render_(ctx_->getUsedGpus(), inactivateDeviceOnThread);
}

void QueryRenderer::render_(const std::set<GpuId>& usedGpus,
                            const bool inactivateDeviceOnThread) {
  try {
    // update everything marked dirty before rendering
    update_();

    if (ctx_->doHitTest() && (!pbo1A_ || !pbo1B_ || !pbo2_)) {
      createPbo_(usedGpus);
    }

    int num_gpus_to_render = usedGpus.size();
    if (num_gpus_to_render) {
      auto& qrm_root_cache = ctx_->getRootGpuCache();
      auto& qrm_root_per_gpu_data = qrm_root_cache.getRootPerGpuData();
      auto per_gpu_data_itr = qrm_root_per_gpu_data.find((*usedGpus.begin()));
      CHECK(per_gpu_data_itr != qrm_root_per_gpu_data.end());
      auto& per_gpu_data = *per_gpu_data_itr;
      if (num_gpus_to_render == 1) {
        auto gl_context =
            OpenGLContext::getGLFromDevice(per_gpu_data->getDeviceContext());
        auto used_fbo = per_gpu_data->getRenderFramebuffer();
        CHECK(used_fbo);
        QueryRenderer::renderPasses(
            qrm_root_per_gpu_data,
            *ctx_,
            {per_gpu_data->getGpuId()},
            nullptr,
            [&gl_context, used_fbo](const std::set<GpuId>&,
                                    const std::set<GpuId>&,
                                    size_t,
                                    size_t,
                                    bool,
                                    bool,
                                    int,
                                    ScaleShPtr& accumulatorScalePtr) {
              if (accumulatorScalePtr && accumulatorScalePtr->getAccumRender()) {
                accumulatorScalePtr->getAccumRender()->render(
                    gl_context, gl_context->getGpuId(), *used_fbo);
              }
            });

        auto aa_fbo = runAntialiasingPass_(per_gpu_data, *used_fbo);
        if (used_fbo->getNumSamples() > 1) {
          used_fbo = aa_fbo;
        }

        if (ctx_->doHitTest()) {
          CHECK(id1APixels_ && id2Pixels_ && pbo1A_ && pbo2_ &&
                used_fbo->getDeviceContext().getGpuId() == pboGpu_);
          used_fbo->copyRowIdBufferToPbo(pbo1A_, true);
          if (id1BPixels_ && pbo1B_) {
            used_fbo->copyRowIdBufferToPbo(pbo1B_, false);
          }
          used_fbo->copyTableIdBufferToPbo(pbo2_);
        }
      } else {
        auto comp_gpu_id = qrm_root_cache.getCompositorGpuId();
        if (comp_gpu_id != per_gpu_data->getGpuId()) {
          per_gpu_data_itr = qrm_root_per_gpu_data.find(comp_gpu_id);
          CHECK(per_gpu_data_itr != qrm_root_per_gpu_data.end());
        }

        auto compositor = qrm_root_cache.getCompositorPtr();
        CHECK(compositor);

        auto used_fbo = compositor->render(this, usedGpus);
        auto aa_fbo = runAntialiasingPass_(*per_gpu_data_itr, *used_fbo);
        if (used_fbo->getNumSamples() > 1) {
          used_fbo = aa_fbo;
        }

        if (ctx_->doHitTest()) {
          CHECK(id1APixels_ && id2Pixels_ && pbo1A_ && pbo2_ &&
                used_fbo->getDeviceContext().getGpuId() == pboGpu_);
          ::GfxDriver::DeviceContext::ContextGuard ctx_guard(
              &used_fbo->getDeviceContext(), false);

          used_fbo->copyRowIdBufferToPbo(pbo1A_, true);
          if (id1BPixels_ && pbo1B_) {
            used_fbo->copyRowIdBufferToPbo(pbo1B_, false);
          }
          used_fbo->copyTableIdBufferToPbo(pbo2_);
        }
      }

      idPixelsDirty_ = true;
    }

    // TODO(scb) ContextGuard
    if (inactivateDeviceOnThread) {
      auto curr_device = GfxDriver::DeviceContext::getCurrentThreadDevice();
      if (curr_device) {
        curr_device->makeInactive();
      }
    }

  } catch (...) {
    clearAll_();
    std::rethrow_exception(std::current_exception());
  }
}

QueryFramebuffer* QueryRenderer::runAntialiasingPass_(const RootPerGpuDataUqPtr& gpuData,
                                                      QueryFramebuffer& rndrFbo) {
  auto aa_pass = gpuData->getSMAAPassPtr();
  auto gl_context = OpenGLContext::getGLFromDevice(gpuData->getDeviceContext());
  auto output_fbo = gpuData->getAntiAliasingFramebuffer();
  CHECK(aa_pass && gl_context->getGpuId() == gpuData->getGpuId() && output_fbo);

  auto in_fbo = rndrFbo.getFramebuffer();
  auto out_fbo = output_fbo->getFramebuffer();
  const auto width = ctx_->getWidth();
  const auto height = ctx_->getHeight();
  aa_pass->runPass(width, height, gl_context, in_fbo, out_fbo);

  // TODO(croot): should this be in QueryRenderSMAAPass::runPass?
  if (rndrFbo.getNumSamples() > 1) {
    CHECK_EQ(output_fbo->getNumSamples(), 1u);
    // only need to blit the id buffers
    rndrFbo.blitToFramebuffer(*output_fbo, 0, 0, width, height, false, true, false);
  }
  return output_fbo;
}

namespace {

std::shared_ptr<uint8_t> getConcatenatedColorSampleBuffers(
    const RootPerGpuDataUqPtr& gpuData,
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

}  // namespace

RawRenderData QueryRenderer::renderRawData() {
  try {
    // update everything marked dirty before rendering
    update_();

    auto used_gpus = ctx_->getUsedGpus();
    if (ctx_->doHitTest() && (!pbo1A_ || !pbo1B_ || !pbo2_)) {
      createPbo_(used_gpus);
    }

    RawRenderData rtn(ctx_->getWidth(), ctx_->getHeight());

    int num_gpus_to_render = used_gpus.size();
    if (num_gpus_to_render) {
      auto& qrm_root_cache = ctx_->getRootGpuCache();
      auto& qrm_root_per_gpu_data = qrm_root_cache.getRootPerGpuData();

      QueryFramebuffer* final_id_fbo = nullptr;

      if (num_gpus_to_render == 1) {
        auto per_gpu_data_itr = qrm_root_per_gpu_data.find((*used_gpus.begin()));
        CHECK(per_gpu_data_itr != qrm_root_per_gpu_data.end());
        auto& per_gpu_data = *per_gpu_data_itr;
        const auto& device_context = per_gpu_data->getDeviceContext();

        auto render_fbo = per_gpu_data->getRenderFramebuffer();
        auto aa_fbo = per_gpu_data->getAntiAliasingFramebuffer();

        // default to this unless changed
        final_id_fbo = render_fbo;

        QueryRenderer::renderPasses(
            qrm_root_per_gpu_data,
            *ctx_,
            {per_gpu_data->getGpuId()},
            nullptr,
            // TODO(scb): while the lambda works, the level of flexibility it provides
            // seems unnecessary? It seems like this could (and should) be reorganized to
            // support a more context driven render flow, where we setup a context class.
            // This will likely be necessary for Vulkan support anyway, since this will
            // all have to be baked into a Pipeline.
            [&per_gpu_data, &aa_fbo, &device_context, &rtn, &render_fbo, &final_id_fbo](
                const std::set<GpuId>& renderUsedGpus,
                const std::set<GpuId>& passUsedGpus,
                size_t width,
                size_t height,
                bool doHitTest,
                bool doDepthTest,
                int passCnt,
                ScaleShPtr& accumulatorScalePtr) {
              if (passUsedGpus.size()) {
                render_fbo->bind();
                CHECK(passUsedGpus.size() == 1);

                std::shared_ptr<uint32_t> row_id_a, row_id_b;
                std::shared_ptr<int32_t> table_id;

                if (accumulatorScalePtr && accumulatorScalePtr->getAccumRender()) {
                  auto& textures =
                      accumulatorScalePtr->getAccumRender()->getTextureArrayRef(
                          device_context.getGpuId());
                  CHECK(textures.size());
                  auto tx_width = textures[0]->getWidth();
                  auto tx_height = textures[0]->getHeight();
                  CHECK(width <= tx_width && height <= tx_height)
                      << width << " > " << tx_width << " or " << height << " > "
                      << tx_height;
                  auto tx_area = tx_width * tx_height;
                  std::vector<uint32_t> accumTextureData(tx_area * textures.size());
                  uint32_t* raw_data_ptr = &accumTextureData[0];
                  for (size_t i = 0; i < textures.size(); ++i, raw_data_ptr += tx_area) {
                    CHECK(textures[i]->getWidth() == tx_width &&
                          textures[i]->getHeight() <= tx_height)
                        << i << ": " << textures[i]->getWidth() << " != " << tx_width
                        << " or " << textures[i]->getHeight() << " != " << tx_height;
                    textures[i]->getPixels(PixelFormat::kR32UI,
                                           raw_data_ptr,
                                           sizeof(uint32_t) * tx_width * tx_height);
                  }

                  if (doHitTest) {
                    if (render_fbo->getNumSamples() > 1) {
                      render_fbo->blitToFramebuffer(*aa_fbo, 0, 0, width, height, false);

                      row_id_a = aa_fbo->readRowIdBuffer(true, 0, 0, width, height);
                      row_id_b = aa_fbo->readRowIdBuffer(false, 0, 0, width, height);
                      table_id = aa_fbo->readTableIdBuffer(0, 0, width, height);

                      final_id_fbo = aa_fbo;
                    } else {
                      row_id_a = render_fbo->readRowIdBuffer(true, 0, 0, width, height);
                      row_id_b = render_fbo->readRowIdBuffer(false, 0, 0, width, height);
                      table_id = render_fbo->readTableIdBuffer(0, 0, width, height);
                    }
                  }

                  rtn.addAccumulationRenderPass(passCnt,
                                                width,
                                                height,
                                                tx_width,
                                                tx_height,
                                                textures.size(),
                                                accumTextureData,
                                                row_id_a,
                                                row_id_b,
                                                table_id);
                } else {
                  if (render_fbo->getNumSamples() > 1) {
                    //
                    // AA on
                    //

                    // get IDs
                    if (doHitTest) {
                      render_fbo->blitToFramebuffer(
                          *aa_fbo, 0, 0, width, height, false, true, false);

                      row_id_a = aa_fbo->readRowIdBuffer(true, 0, 0, width, height);
                      row_id_b = aa_fbo->readRowIdBuffer(false, 0, 0, width, height);
                      table_id = aa_fbo->readTableIdBuffer(0, 0, width, height);

                      final_id_fbo = aa_fbo;
                    }

                    // get color
                    auto pixels = getConcatenatedColorSampleBuffers(
                        per_gpu_data, *render_fbo, width, height);

                    // add pass
                    rtn.addColorRenderPass(passCnt,
                                           width,
                                           height,
                                           4,
                                           render_fbo->getNumSamples(),
                                           pixels,
                                           row_id_a,
                                           row_id_b,
                                           table_id);
                  } else {
                    //
                    // AA off
                    //

                    // get IDs
                    if (doHitTest) {
                      row_id_a = render_fbo->readRowIdBuffer(true, 0, 0, width, height);
                      row_id_b = render_fbo->readRowIdBuffer(false, 0, 0, width, height);
                      table_id = render_fbo->readTableIdBuffer(0, 0, width, height);
                    }

                    // get color
                    auto pixels = render_fbo->readColorBuffer(0, 0, width, height);

                    // add pass
                    rtn.addColorRenderPass(passCnt,
                                           width,
                                           height,
                                           4,
                                           1,
                                           pixels,
                                           row_id_a,
                                           row_id_b,
                                           table_id);
                  }
                }
                device_context.setClearColor(0, 0, 0, 0);
                device_context.clearAll();
              } else {
                rtn.addEmptyRenderPass(passCnt, width, height);
              }
            });
      } else {
        auto comp_gpu_id = qrm_root_cache.getCompositorGpuId();
        auto comp_gpu_data_itr = qrm_root_per_gpu_data.find(comp_gpu_id);
        CHECK(comp_gpu_data_itr != qrm_root_per_gpu_data.end());
        auto& comp_gpu_data = *comp_gpu_data_itr;

        auto compositor = qrm_root_cache.getCompositorPtr();
        CHECK(compositor);

        auto aa_fbo = comp_gpu_data->getAntiAliasingFramebuffer();

        final_id_fbo = compositor->render(
            this,
            used_gpus,
            nullptr,
            [&comp_gpu_data, &rtn, &aa_fbo, &compositor](
                const std::set<GpuId>& renderUsedGpus,
                const std::set<GpuId>& passUsedGpus,
                size_t width,
                size_t height,
                bool doHitTest,
                bool doDepthTest,
                int pass_cnt,
                ScaleShPtr& accumulatorScalePtr) {
              if (passUsedGpus.size()) {
                const auto& device_context = compositor->getDeviceContext();
                ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&device_context,
                                                                   false);

                auto comp_fbo = compositor->getFramebuffer();
                comp_fbo->bind();

                std::shared_ptr<uint32_t> row_id_a, row_id_b;
                std::shared_ptr<int32_t> table_id;

                if (accumulatorScalePtr) {
                  // copy accumulation buffers
                  auto tex_array = compositor->getAccumulationTextureArrayPtr();
                  auto tx_width = tex_array->getWidth();
                  auto tx_height = tex_array->getHeight();
                  auto tx_depth = tex_array->getDepth();
                  CHECK(width <= tx_width && height <= tx_height)
                      << width << " > " << tx_width << " or " << height << " > "
                      << tx_height;
                  std::vector<uint32_t> tex_array_data(tx_width * tx_height * tx_depth);
                  auto buffer_size = tx_width * tx_height * tx_depth * sizeof(uint32_t);
                  tex_array->getPixels(
                      PixelFormat::kR32UI, &tex_array_data[0], buffer_size);

                  if (doHitTest) {
                    if (comp_fbo->getNumSamples() > 1) {
                      // BLIT the IDs to the single-sample AA FBO
                      comp_fbo->blitToFramebuffer(
                          *aa_fbo, 0, 0, width, height, false, true, false);

                      // and read them from there
                      row_id_a = aa_fbo->readRowIdBuffer(true, 0, 0, width, height);
                      row_id_b = aa_fbo->readRowIdBuffer(false, 0, 0, width, height);
                      table_id = aa_fbo->readTableIdBuffer(0, 0, width, height);
                    } else {
                      // read directly from the compositor FBO
                      row_id_a = comp_fbo->readRowIdBuffer(true, 0, 0, width, height);
                      row_id_b = comp_fbo->readRowIdBuffer(false, 0, 0, width, height);
                      table_id = comp_fbo->readTableIdBuffer(0, 0, width, height);
                    }
                  }

                  rtn.addAccumulationRenderPass(pass_cnt,
                                                width,
                                                height,
                                                tx_width,
                                                tx_height,
                                                tx_depth,
                                                tex_array_data,
                                                row_id_a,
                                                row_id_b,
                                                table_id);
                } else {
                  if (comp_fbo->getNumSamples() > 1) {
                    //
                    // AA on
                    //

                    // get IDs
                    if (doHitTest) {
                      // BLIT the single-sample IDs to the AA FBO
                      comp_fbo->blitToFramebuffer(
                          *aa_fbo, 0, 0, width, height, false, true, false);

                      // then read them
                      row_id_a = aa_fbo->readRowIdBuffer(true, 0, 0, width, height);
                      row_id_b = aa_fbo->readRowIdBuffer(false, 0, 0, width, height);
                      table_id = aa_fbo->readTableIdBuffer(0, 0, width, height);
                    }

                    // get color
                    auto pixels = getConcatenatedColorSampleBuffers(
                        comp_gpu_data, *comp_fbo, width, height);

                    // add pass
                    rtn.addColorRenderPass(pass_cnt,
                                           width,
                                           height,
                                           4,
                                           comp_fbo->getNumSamples(),
                                           pixels,
                                           row_id_a,
                                           row_id_b,
                                           table_id);
                  } else {
                    //
                    // AA off
                    //

                    // get IDs
                    if (doHitTest) {
                      row_id_a = comp_fbo->readRowIdBuffer(true, 0, 0, width, height);
                      row_id_b = comp_fbo->readRowIdBuffer(false, 0, 0, width, height);
                      table_id = comp_fbo->readTableIdBuffer(0, 0, width, height);
                    }

                    // get color
                    auto pixels = comp_fbo->readColorBuffer(0, 0, width, height);

                    // add pass
                    rtn.addColorRenderPass(pass_cnt,
                                           width,
                                           height,
                                           4,
                                           1,
                                           pixels,
                                           row_id_a,
                                           row_id_b,
                                           table_id);
                  }
                }
                device_context.setClearColor(0, 0, 0, 0);
                device_context.clearAll();
              }
            });

        if (final_id_fbo->getNumSamples() > 1) {
          if (ctx_->doHitTest()) {
            // only need to blit the id buffers
            const auto& device_context = final_id_fbo->getDeviceContext();
            ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&device_context, false);
            final_id_fbo->blitToFramebuffer(
                *aa_fbo, 0, 0, ctx_->getWidth(), ctx_->getHeight(), false, true, false);
          }
          final_id_fbo = aa_fbo;
        }

        CHECK(final_id_fbo->getNumSamples() == 1);
      }

      if (final_id_fbo && ctx_->doHitTest()) {
        const auto& device_context = final_id_fbo->getDeviceContext();
        CHECK(id1APixels_ && id2Pixels_ && pbo1A_ && pbo2_ &&
              device_context.getGpuId() == pboGpu_);
        ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&device_context, false);

        final_id_fbo->copyRowIdBufferToPbo(pbo1A_, true);
        if (id1BPixels_ && pbo1B_) {
          final_id_fbo->copyRowIdBufferToPbo(pbo1B_, false);
        }
        final_id_fbo->copyTableIdBufferToPbo(pbo2_);
      }

      idPixelsDirty_ = true;
    }
    return rtn;
  } catch (...) {
    clearAll_();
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
  {
    START_RENDERER_TIMER(render_timer);
    render_(used_gpus, false);
    STOP_RENDERER_TIMER(render_timer, nullptr, INFO, "render");
  }

  try {
    START_RENDERER_TIMER(png_timer);

    int width = ctx_->getWidth();
    int height = ctx_->getHeight();
    std::shared_ptr<unsigned char> pixels = nullptr;

    // TODO(scb): should we ever be able to even get here if numGpus < 1?
    int num_gpus = used_gpus.size();
    if (num_gpus) {
      auto& qrm_root_cache = ctx_->getRootGpuCache();
      auto& qrm_root_per_gpu_data = qrm_root_cache.getRootPerGpuData();
      if (num_gpus > 1) {
        auto comp_gpu_id = qrm_root_cache.getCompositorGpuId();
        auto comp_gpu_data_itr = qrm_root_per_gpu_data.find(comp_gpu_id);
        CHECK(comp_gpu_data_itr != qrm_root_per_gpu_data.end());
        auto& comp_gpu_data = *comp_gpu_data_itr;

        auto compositor = qrm_root_cache.getCompositorPtr();
        CHECK(compositor);

        const auto& device_context = compositor->getDeviceContext();
        ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&device_context, true);

        auto aa_fbo = comp_gpu_data->getAntiAliasingFramebuffer();
        if (aa_fbo) {
          aa_fbo->bind();
          pixels = aa_fbo->readColorBuffer(0, 0, width, height);
        } else {
          pixels = compositor->readColorBuffer(0, 0, width, height);
        }
      } else {
        auto per_gpu_data_itr = qrm_root_per_gpu_data.find(*used_gpus.begin());
        CHECK(per_gpu_data_itr != qrm_root_per_gpu_data.end());
        auto& per_gpu_data = *per_gpu_data_itr;
        const auto& deviceContext = per_gpu_data->getDeviceContext();
        auto aa_fbo = per_gpu_data->getAntiAliasingFramebuffer();
        if (!aa_fbo) {
          aa_fbo = per_gpu_data->getRenderFramebuffer();
        }

        ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&deviceContext, true);

        aa_fbo->bind();
        pixels = aa_fbo->readColorBuffer(0, 0, width, height);
      }
    } else if (width > 0 && height > 0) {
      pixels.reset(new unsigned char[width * height * 4],
                   std::default_delete<unsigned char[]>());
      std::memset(pixels.get(), 0, width * height * 4 * sizeof(unsigned char));

      if (ctx_->doHitTest()) {
        // clear out the id buffer
        id1APixels_->resetToDefault();
        if (id1BPixels_) {
          id1BPixels_->resetToDefault();
        }
        id2Pixels_->resetToDefault();
      }
    }

    auto r = PngData(width, height, pixels, compressionLevel);

    STOP_RENDERER_TIMER(png_timer, nullptr, INFO, "makepng");

    return r;
  } catch (...) {
    clearAll_();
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
    update_();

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
    if (ctx_->doHitTest() && (!pbo1A_ || !pbo1B_ || !pbo2_)) {
      createPbo_({device_context.getGpuId()}, width, height);
    }

    if (width > 0 && height > 0) {
      if (buffers.size()) {
        auto& qrm_root_per_gpu_data = qrm_root_cache.getRootPerGpuData();
        auto per_gpu_data_itr = qrm_root_per_gpu_data.find(device_context.getGpuId());
        CHECK(per_gpu_data_itr != qrm_root_per_gpu_data.end());
        auto& per_gpu_data = *per_gpu_data_itr;

        ::GfxDriver::DeviceContext::ContextGuard ctx_guard(
            &device_context,
            false);  // TODO(scb): deactivate?

        // get the FBO the compositor is rendering into
        auto fbo = dist_compositor.getFramebufferPtr();
        CHECK(fbo);
        CHECK(fbo->getNumSamples() == 1 || fbo->getNumSamples() == 4);

        // render the image
        dist_compositor.render(*ctx_, buffers);

        // do final SMAA and BLIT to single-sample target
        auto aa_fbo = runAntialiasingPass_(per_gpu_data, *fbo);
        if (fbo->getNumSamples() > 1) {
          fbo = aa_fbo;
        }

        // fetch IDs
        if (ctx_->doHitTest()) {
          // copy row/table id data over to the pbos for lazy device->host transfer
          CHECK(id1APixels_ && id2Pixels_ && pbo1A_ && pbo2_ &&
                device_context.getGpuId() == pboGpu_);
          fbo->copyRowIdBufferToPbo(pbo1A_, true);
          if (id1BPixels_ && pbo1B_) {
            fbo->copyRowIdBufferToPbo(pbo1B_, false);
          }
          fbo->copyTableIdBufferToPbo(pbo2_);
        }

        // now fetch the color buffer
        pixels = fbo->readColorBuffer(0, 0, width, height);

        // mark the host row id/table id caches as dirty
        idPixelsDirty_ = true;
      } else {
        pixels.reset(new unsigned char[width * height * 4],
                     std::default_delete<unsigned char[]>());
        std::memset(pixels.get(), 0, width * height * 4 * sizeof(unsigned char));
        if (ctx_->doHitTest()) {
          // clear out the id buffer
          id1APixels_->resetToDefault();
          if (id1BPixels_) {
            id1BPixels_->resetToDefault();
          }
          id2Pixels_->resetToDefault();
        }
      }
    }

    return PngData(width, height, pixels, compressionLevel);
  } catch (...) {
    clearAll_();
    std::rethrow_exception(std::current_exception());
  }
}

bool QueryRenderer::updateIdBuffers_() {
  if (id1APixels_ && id2Pixels_) {
    if (idPixelsDirty_) {
      size_t width = ctx_->getWidth();
      size_t height = ctx_->getHeight();
      CHECK(id1APixels_->getWidth() == width && id1APixels_->getHeight() == height &&
            id2Pixels_->getWidth() == width && id2Pixels_->getHeight() == height);

      unsigned int* raw_ids_1a = id1APixels_->getDataPtr();
      int* raw_ids_2 = id2Pixels_->getDataPtr();

      auto& qrm_root_per_gpu_data = ctx_->getRootGpuCache().getRootPerGpuData();
      auto per_gpu_data_itr = qrm_root_per_gpu_data.find(pboGpu_);

      if (per_gpu_data_itr != qrm_root_per_gpu_data.end()) {
        auto& per_gpu_data = *per_gpu_data_itr;
        ::GfxDriver::DeviceContext::ContextGuard ctx_guard(
            &per_gpu_data->getDeviceContext(), true);
        pbo1A_->readIdBuffer(width, height, raw_ids_1a);
        if (id1BPixels_ && pbo1B_) {
          auto raw_ids_1b = id1BPixels_->getDataPtr();
          pbo1B_->readIdBuffer(width, height, raw_ids_1b);
        }
        pbo2_->readIdBuffer(width, height, raw_ids_2);
        releasePbo_();
      }

      idPixelsDirty_ = false;
    }
    return true;
  }
  return false;
}

HitInfo QueryRenderer::getIdAt(size_t x, size_t y, size_t pixelRadius) {
  RUNTIME_EX_ASSERT(ctx_->doHitTest(),
                    "QueryRenderer " + std::string(ctx_->getRenderSession()) +
                        " was not initialized for hit-testing.");

  try {
    uint64_t id = 0;
    int table_id = 0;

    if (id1APixels_ && id2Pixels_) {
      size_t width = ctx_->getWidth();
      size_t height = ctx_->getHeight();
      if (x < width && y < height) {
        // make sure we have fully updated our cached ids first before accessing
        updateIdBuffers_();

        if (pixelRadius == 0) {
          id = static_cast<uint64_t>(id1APixels_->get(x, y));
          if (id1BPixels_) {
            id |= (static_cast<uint64_t>(id1BPixels_->get(x, y)) << 32);
          }
          table_id = id2Pixels_->get(x, y);
        } else {
          using KernelMap = std::unordered_map<size_t, Array2df>;
          static KernelMap gaussKernels;

          size_t pixel_radius_2x_plus_1 = pixelRadius * 2 + 1;
          auto itr = gaussKernels.find(pixelRadius);
          if (itr == gaussKernels.end()) {
            itr = gaussKernels.insert(
                itr,
                std::make_pair(pixelRadius,
                               createGaussianKernel(pixel_radius_2x_plus_1, 0.75)));
          }

          const Array2df& kernel = itr->second;
          Array2dui ids_1a(pixel_radius_2x_plus_1, pixel_radius_2x_plus_1);
          Array2dui ids_1b(pixel_radius_2x_plus_1, pixel_radius_2x_plus_1);
          Array2di ids_2(pixel_radius_2x_plus_1, pixel_radius_2x_plus_1);

          ids_1a.copyFromPixelCenter(*id1APixels_,
                                     x,
                                     y,
                                     pixelRadius,
                                     pixelRadius,
                                     pixelRadius,
                                     pixelRadius,
                                     ::GfxDriver::Objects::WrapType::USE_DEFAULT);

          if (id1BPixels_) {
            ids_1b.copyFromPixelCenter(*id1BPixels_,
                                       x,
                                       y,
                                       pixelRadius,
                                       pixelRadius,
                                       pixelRadius,
                                       pixelRadius,
                                       ::GfxDriver::Objects::WrapType::USE_DEFAULT);
          }

          ids_2.copyFromPixelCenter(*id2Pixels_,
                                    x,
                                    y,
                                    pixelRadius,
                                    pixelRadius,
                                    pixelRadius,
                                    pixelRadius,
                                    ::GfxDriver::Objects::WrapType::USE_DEFAULT);

          // build up the counter
          std::unordered_map<unsigned int, std::unordered_map<uint64_t, float>>
              id_counter_map;
          decltype(id_counter_map)::iterator table_id_itr;
          std::unordered_map<uint64_t, float>::iterator id_itr;
          for (size_t i = 0; i < pixel_radius_2x_plus_1; ++i) {
            for (size_t j = 0; j < pixel_radius_2x_plus_1; ++j) {
              id = static_cast<uint64_t>(ids_1a[i][j]);
              id |= (static_cast<uint64_t>(ids_1b[i][j]) << 32);
              table_id = ids_2[i][j];

              // TODO(croot): what about cases where there's no table id defined?
              if (id > 0 &&
                  kernel[i][j] >
                      0) {  // don't include empty pixels or gaussian distro outliers
                if ((table_id_itr = id_counter_map.find(table_id)) ==
                    id_counter_map.end()) {
                  table_id_itr = id_counter_map.insert(
                      table_id_itr,
                      std::make_pair(table_id,
                                     std::unordered_map<uint64_t, float>({{id, 0.0}})));
                }

                if ((id_itr = table_id_itr->second.find(id)) ==
                    table_id_itr->second.end()) {
                  id_itr = table_id_itr->second.insert(id_itr, std::make_pair(id, 0.0));
                }
                id_itr->second += kernel[i][j];
              }
            }
          }

          if (id_counter_map.size() == 0) {
            id = 0;
            table_id = 0;
          } else if (id_counter_map.size() == 1) {
            table_id_itr = id_counter_map.begin();
            if (table_id_itr->second.size() == 1) {
              id = table_id_itr->second.begin()->first;
            } else {
              id_itr = std::max_element(table_id_itr->second.begin(),
                                        table_id_itr->second.end(),
                                        idCounterCompare);
              id = id_itr->first;
            }
            table_id = table_id_itr->first;
          } else {
            std::vector<std::tuple<unsigned int, uint64_t, float>> flattened(
                id_counter_map.size());

            size_t idx = 0;
            std::for_each(id_counter_map.begin(),
                          id_counter_map.end(),
                          [&flattened, &idx](auto& item) {
                            auto itr = std::max_element(
                                item.second.begin(), item.second.end(), idCounterCompare);
                            flattened[idx++] =
                                std::make_tuple(item.first, itr->first, itr->second);
                          });

            auto itr = std::max_element(
                flattened.begin(), flattened.end(), [](auto& item, auto& item2) {
                  return std::get<2>(item) < std::get<2>(item2);
                });
            id = std::get<1>(*itr);
            table_id = std::get<0>(*itr);
          }
        }
      }
    }

    auto rtnTableId = static_cast<TableId>((std::abs(table_id) >> 17) *
                                           (std::signbit(table_id) ? -1 : 1));
    auto dataId = static_cast<uint8_t>((std::abs(table_id) >> 12) & 31);
    auto nodeIdx = static_cast<int16_t>(std::abs(table_id) & 4095);
    return HitInfo(rtnTableId, id, dataId, nodeIdx);
  } catch (...) {
    clearAll_();
    std::rethrow_exception(std::current_exception());
  }
}

std::string QueryRenderer::getVegaTableNameFromIndex(const int8_t dataId) const {
  if (dataId < 0 || static_cast<size_t>(dataId) >= ctx_->dataTableMap_.size()) {
    return "";
  }

  return ctx_->dataTableMap_[dataId]->getName();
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
      ctx_->dataTableMap_.begin(),
      ctx_->dataTableMap_.end(),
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

size_t QueryRenderer::getNumTotalMarks() const {
  return ctx_->getNumTotalMarks();
}

size_t QueryRenderer::getNumAggRenderableMarks() const {
  return ctx_->getNumAggRenderableMarks();
}

size_t QueryRenderer::getNumSoloAggRenderableMarks() const {
  return ctx_->getNumSoloAggRenderableMarks();
}

void QueryRenderer::applyProjectionTransforms() const {
  // TODO(adb): for now, we will just apply a transform to each data table for each mark.
  // In the future, we will need to be smarter about not applying the same transform
  // twice. In the distant future, we will also need to be smarter about dealing with the
  // case where two marks with different projections reference the same data (not allowed,
  // for now)

  for (auto const& mark : ctx_->markConfigs_) {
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

AggDataMap QueryRenderer::getAggDataMapAndClearOpp() const {
  return ctx_->getAggDataMapAndClearOpp();
}

void QueryRenderer::setAggDataMap(const AggDataMap& mergedData) {
  ctx_->setAggDataMap(mergedData,
                      QueryRendererContext::DistribDataAggMode::POST_AGGREGATION);
}

std::string QueryRenderer::serializeToVega() const {
  return ctx_->serializeToVega();
}

}  // namespace QueryRenderer
