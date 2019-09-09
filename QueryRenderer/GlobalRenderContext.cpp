#include "GlobalRenderContext.h"

#include <CudaMgr/CudaMgr.h>
#include <GfxDriver/DeviceContext.h>
#include <GfxDriver/DriverInstance.h>
#include <GfxDriver/Settings/RendererSettings.h>
#include <GfxDriver/Settings/WindowSettings.h>

#include "QueryRenderManager.h"
#include "QueryRendererContext.h"

#include "QueryRenderer/Cache/PolyCache.h"
#include "QueryRenderer/Cache/ResultCache.h"
#include "QueryRenderer/Rendering/DistributedRenderBufferCompositor.h"
#include "QueryRenderer/Rendering/QueryRenderCompositor.h"

#ifdef HAVE_CUDA
// don't reorder
#include <cuda.h>
#if CUDA_VERSION < 10010
using namespace gl;  // note, we need to do this before importing from cudaGL.h
#endif               // CUDA_VERSION < 10010
#include <cudaGL.h>
#endif  // HAVE_CUDA

namespace QueryRenderer {

using ::GfxDriver::DeviceContext;

namespace {
inline size_t getDefaultWidth() {
  return 1;
}
inline size_t getDefaultHeight() {
  return 1;
}
}  // namespace

GlobalRenderContext::GlobalRenderContext(const QueryRenderManager& qrm,
                                         const GfxDriver::ShaderManager& shader_mgr,
                                         const int32_t numGpus,
                                         const int32_t startGpu,
                                         const size_t renderMemBytes,
                                         const size_t renderPolyCacheBytes,
                                         const uint32_t numSamples)
    : render_mgr_(qrm)
    , shader_mgr_(shader_mgr)
    , query_result_cache_(std::make_unique<QueryResultCache>())
    , num_gpus_(numGpus)
    , start_gpu_(startGpu)
    , render_mem_bytes_(renderMemBytes)
    , render_poly_cache_bytes_(renderPolyCacheBytes)
    , num_samples_(numSamples) {
  CHECK(query_result_cache_);
}

GlobalRenderContext::~GlobalRenderContext() {
  // clear out the compositors first
  if (compositor_) {
    DeviceContext::ContextGuard ctx_guard(&compositor_->getDeviceContext(), false);
    compositor_ = nullptr;
  }

  if (distributed_compositor_) {
    DeviceContext::ContextGuard ctx_guard(&distributed_compositor_->getDeviceContext(),
                                          false);
    distributed_compositor_ = nullptr;
  }
}

void GlobalRenderContext::init(GfxDriver::DriverInstance& gfxDriver) {
  if (isInitialized()) {
    return;
  }

  using WindowSettings = ::GfxDriver::Settings::WindowSettings;
  using RendererSettings = ::GfxDriver::Settings::RendererSettings;
  using IntSetting = ::GfxDriver::Settings::IntSetting;
  using StrSetting = ::GfxDriver::Settings::StrSetting;
  using IntConstant = ::GfxDriver::Settings::IntConstant;

  auto cuda_mgr = render_mgr_.getCudaMgr();

#ifdef HAVE_CUDA
  CHECK(cuda_mgr);
  uint32_t cuda_device_count;
  std::vector<CUdevice> cuda_devices(GfxDriver::maxRenderDevices);
#endif

  int32_t max_num_gpus = static_cast<int32_t>(gfxDriver.getNumGpus());

  // TODO(scb): explicit pairing between cuda and rendering using a list of devices
  // to allow non-contiguous device selection
  if (num_gpus_ <= 0) {
    const_cast<int32_t&>(num_gpus_) = max_num_gpus - start_gpu_;
    // if using all available gpus, we must start on gpu 0
    const_cast<int32_t&>(start_gpu_) = 0;
  } else {
    RUNTIME_EX_ASSERT(start_gpu_ < max_num_gpus,
                      "QueryRenderManager initialization - Invalid start GPU: " +
                          std::to_string(start_gpu_) + ". There is only " +
                          std::to_string(max_num_gpus) + " GPU" +
                          (max_num_gpus > 1 ? "s" : "") + " available.");
    RUNTIME_EX_ASSERT(num_gpus_ <= max_num_gpus,
                      "QueryRenderManager initialization is requesting the use of " +
                          std::to_string(num_gpus_) + "GPU" +
                          (max_num_gpus > 1 ? "s" : "") + " but only " +
                          std::to_string(max_num_gpus) + " are available for rendering.");
  }

  if (cuda_mgr) {
    RUNTIME_EX_ASSERT(
        num_gpus_ <= static_cast<int32_t>(cuda_mgr->getAllDeviceProperties().size()),
        "There's a synchronization issue between CUDA/GL devices. CudaMgr num devices: " +
            std::to_string(cuda_mgr->getAllDeviceProperties().size()) +
            ", num GL devices: " + std::to_string(num_gpus_));
  }

  const auto default_width = getDefaultWidth();
  const auto default_height = getDefaultHeight();

  // setup the window settings
  WindowSettings window_settings;
  window_settings.setViewport(0, 0, default_width, default_height);

  // use a pbuffer as the draw type. This will essentiall create an offline window
  // that isn't dependent on a window server.
  window_settings.setIntSetting(IntSetting::DRAWABLE_TYPE, IntConstant::PBUFFER);
  std::string window_name = "QueryRenderer on GPU ";

  // create renderer settings that will be compatible with the window's settings.
  RendererSettings renderer_settings(window_settings);

  uint32_t end_device = start_gpu_ + num_gpus_;
  uint32_t start_device = start_gpu_;

  for (uint32_t i = start_device; i < end_device; ++i) {
    DeviceContext::ContextGuard ctx_guard(nullptr, true);

    window_settings.setStrSetting(StrSetting::NAME, window_name + std::to_string(i));
    renderer_settings.setIntSetting(IntSetting::GPU_ID, i);
    auto itr = gpu_data_map_.insert(std::make_unique<RootPerGpuData>(
        gfxDriver.createDeviceContext(window_settings, renderer_settings, shader_mgr_),
        shader_mgr_));

    auto& device_context = itr.first->get()->getDeviceContext();
    ctx_guard.activate(&device_context);

#if defined(HAVE_CUDA) && defined(MAPDGL)
    cuGLGetDevices(&cuda_device_count,
                   &cuda_devices[0],
                   ::GfxDriver::maxRenderDevices,
                   CU_GL_DEVICE_LIST_ALL);
    CHECK(cuda_device_count == 1) << "Expected 1 compatible cuda device for gl context "
                                  << i << " but got " << cuda_device_count;
    RUNTIME_EX_ASSERT(
        cuda_devices[0] == cuda_mgr->getAllDeviceProperties()[i - start_device].device,
        "There's a synchronization issue between CUDA/OpenGL devices");
#endif
  }

  // TODO(scb): This can be folded into this function body now, but I'm keeping it
  // separate pending a proper cleanup pass on QRM and GlobalRenderContext
  initCachesAndResources();
}

void GlobalRenderContext::initCachesAndResources() {
  auto cuda_mgr = render_mgr_.getCudaMgr();
  uint32_t end_device = start_gpu_ + num_gpus_;
  uint32_t start_device = start_gpu_;
  RootPerGpuData* gpu_data;

  const auto default_width = getDefaultWidth();
  const auto default_height = getDefaultHeight();

  // deactivate renderer after initialization
  DeviceContext::ContextGuard ctx_guard(nullptr, true);

  // now build the global gpu resources. This is done after all contexts have been built
  // so we know what extensions are supported on all.
  for (auto i = start_device; i < end_device; ++i) {
    if (cuda_mgr) {
      // need to set a cuda context before creating gl/cuda interop buffers
      cuda_mgr->setContext(i - start_device);
    }

    auto itr = gpu_data_map_.find(i);
    CHECK(itr != gpu_data_map_.end());
    gpu_data = itr->get();

    CHECK(gpu_data->deviceContextPtr != nullptr);

    auto const& device_context = gpu_data->getDeviceContext();
    auto& rsrc_mgr = gpu_data->getResourceManager();
    DeviceContext::ContextGuard ctx_guard(&device_context, true);

    if (i == start_device && num_gpus_ > 1) {
      compositor_ = std::make_unique<QueryRenderCompositor>(
          *this,
          cuda_mgr,
          device_context,
          default_width,
          default_height,
          num_samples_,
          true,
          // TODO(croot): do depth testing/stenciling in the compositor.
          false,
          false);
    }

    // TODO(croot): can make the query result buffer a unique ptr when the embedded data
    // is decoupled from the BaseQueryDataTableVBO class in QueryDataLayout.cpp and the
    // PerGpuData.vbo in that class is made into a pointer or reference.
    gpu_data->queryResultBufferPtr =
        (render_mem_bytes_
             ? std::make_shared<QueryResultVertexBuffer>(rsrc_mgr, render_mem_bytes_)
             : nullptr);

    // create a framebuffer for anti-aliasing.
    // If multi-sampling is enabled, this is used to blit the multi-sampled framebuffers
    // into Otherwise it's used to store the output of an anti-aliasing post-processing
    // pass

    // NOTE: the anti-aliasing framebuffer and smaa pass need to be built before the
    // compositor. This is because the aaFramebuffer and the smaa pass is used
    // by the EGL compositor when multi-sampling is enabled. This is because
    // the EGL compositor uses these resources to blit/sample multi-sampled textures
    // because the EGL compositor does not support multi-sampled textures
    gpu_data->aaFramebufferPtr = std::make_unique<QueryFramebuffer>(
        device_context, default_width, default_height, true, false, false, 1);

    gpu_data->smaaPassPtr = std::make_unique<QueryRenderSMAAPass>(
        device_context,
        shader_mgr_,
        default_width,
        default_height,
        num_samples_,
        QueryRenderSMAAPass::SMAAQualityPreset::kHigh,
        QueryRenderSMAAPass::SMAAEdgeDetectionType::kLuma);

    if (compositor_) {
      // TODO(scb) what? why?
      const bool override_compositor_depth = true;
      const bool override_compositor_stencil = true;
      gpu_data->msFramebufferPtr =
          std::make_unique<QueryFramebuffer>(compositor_.get(),
                                             device_context,
                                             &override_compositor_depth,
                                             &override_compositor_stencil);
    } else {
      gpu_data->msFramebufferPtr = std::make_unique<QueryFramebuffer>(
          device_context, default_width, default_height, true, true, true, num_samples_);
    }

    gpu_data->pboPoolUIntPtr =
        std::make_unique<QueryIdMapPboPool<unsigned int>>(rsrc_mgr);
    gpu_data->pboPoolIntPtr = std::make_unique<QueryIdMapPboPool<int>>(rsrc_mgr);

    gpu_data->vboBufferPoolPtr =
        std::make_unique<QueryBufferPool<QueryResultVertexBuffer>>(rsrc_mgr);
    gpu_data->iboBufferPoolPtr =
        std::make_unique<QueryBufferPool<QueryResultIndexBuffer>>(rsrc_mgr);
    gpu_data->ssboBufferPoolPtr =
        std::make_unique<QueryBufferPool<QueryResultShaderStorageBuffer>>(rsrc_mgr);
    gpu_data->indiboBufferPoolPtr =
        std::make_unique<QueryBufferPool<QueryResultIndirectIbo>>(rsrc_mgr);
    gpu_data->indvboBufferPoolPtr =
        std::make_unique<QueryBufferPool<QueryResultIndirectVbo>>(rsrc_mgr);
  }

  // now initialize the query caches now that everything's been initialized
  poly_cache_map_ =
      std::make_unique<SqlPolyQueryCacheMap>(*this, render_poly_cache_bytes_);
}

bool GlobalRenderContext::isInitialized() const {
  if (!gpu_data_map_.empty()) {
    auto itr = gpu_data_map_.begin();
    // TODO(scb): With the changes to go fully lazy on initialization these subsequent
    // tests are irrelevant, but I'm leaving them for now until QRM and
    // GlobalRenderContext go through dedicated cleanup passes.
    if ((*itr)->msFramebufferPtr) {
      CHECK(!render_mem_bytes_ || (*itr)->queryResultBufferPtr) << render_mem_bytes_;
      CHECK((*itr)->aaFramebufferPtr);
      CHECK((*itr)->smaaPassPtr);
      CHECK((*itr)->pboPoolUIntPtr);
      CHECK((*itr)->pboPoolIntPtr);
      CHECK((*itr)->vboBufferPoolPtr);
      CHECK((*itr)->iboBufferPoolPtr);
      CHECK((*itr)->ssboBufferPoolPtr);
      CHECK((*itr)->indiboBufferPoolPtr);
      CHECK((*itr)->indvboBufferPoolPtr);
      return true;
    }
  }
  return false;
}

void GlobalRenderContext::clearGpuMemory() {
  // to force proper teardown, we need to clear out the distributed compositor first
  distributed_compositor_.reset();
  for (auto& gpu_data : gpu_data_map_) {
    gpu_data->_clearResources();
  }
  poly_cache_map_.reset();
  compositor_.reset();
  gpu_data_map_.clear();

  // clearing the hit-test cache here too because it doesn't make sense to hold on to that
  // cache after all the above is cleared
  query_result_cache_->clear();
}
void GlobalRenderContext::clearCpuMemory() {
  query_result_cache_->clear();
}

GpuId GlobalRenderContext::getStartGpuId() const {
  const RootPerGpuDataMap_in_order& in_order = gpu_data_map_.get<inorder>();
  CHECK(in_order.size());
  return in_order[0]->getGpuId();
}

bool GlobalRenderContext::isGpuIdValid(GpuId gpu_id) const {
  return gpu_data_map_.find(gpu_id) != gpu_data_map_.end();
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
DistributedRenderBufferCompositor* GlobalRenderContext::getDistributedCompositor(
    const QueryRendererContext& ctx) {
  RUNTIME_EX_ASSERT(
      gpu_data_map_.size(),
      "Cannot get a distributed render compositor. There are no devices initialized.");

  if (!distributed_compositor_ && ctx.isAggregatorRender()) {
    // TODO(scb): shouldn't this be in_order to ensure it's the start gpu?
    auto gpu_data_itr = gpu_data_map_.begin();
    auto fbo = (*gpu_data_itr)->getRenderFramebuffer();
    CHECK(fbo->getNumSamples() == 4);  // until [BE-3318] is done
    distributed_compositor_ =
        std::make_unique<DistributedRenderBufferCompositor>(*fbo, shader_mgr_);
    CHECK(distributed_compositor_);
  }
  return distributed_compositor_.get();
}

GpuId GlobalRenderContext::getCompositorGpuId() const {
  RUNTIME_EX_ASSERT(compositor_ != nullptr,
                    "Cannot get the compositor gpu id. The compositor is uninitialized.");

  return compositor_->getDeviceContext().getGpuId();
}

const GfxDriver::ShaderManager& GlobalRenderContext::getShaderManager() const {
  return shader_mgr_;
}

const QueryRenderer& GlobalRenderContext::getRenderer() const {
  return render_mgr_.getRenderer();
}

bool GlobalRenderContext::hasPolyTableGpuCache(const std::string& tableName) const {
  if (!poly_cache_map_) {
    return false;
  }
  return poly_cache_map_->hasCache(tableName);
}
bool GlobalRenderContext::hasPolyTableGpuCache(const std::string& tableName,
                                               const GpuId gpuId) const {
  if (!poly_cache_map_) {
    return false;
  }
  return poly_cache_map_->hasCache(tableName, gpuId);
}

bool GlobalRenderContext::hasPolyTableGpuCache(const std::string& tableName,
                                               const std::string& sqlStr) const {
  if (!poly_cache_map_) {
    return false;
  }
  return poly_cache_map_->hasCache(tableName, sqlStr);
}

bool GlobalRenderContext::hasPolyTableGpuCache(const std::string& tableName,
                                               const std::string& sqlStr,
                                               const GpuId gpuId) const {
  if (!poly_cache_map_) {
    return false;
  }
  return poly_cache_map_->hasCache(tableName, sqlStr, gpuId);
}

}  // namespace QueryRenderer
