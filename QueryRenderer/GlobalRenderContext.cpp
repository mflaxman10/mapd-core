#include "GlobalRenderContext.h"

#include "CudaMgr/CudaMgr.h"
#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/DriverInstance.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "QueryRenderer/Cache/PolyCache.h"
#include "QueryRenderer/Cache/ResultCache.h"
#include "QueryRenderer/QueryRenderManager.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Rendering/DistributedRenderBufferCompositor.h"
#include "QueryRenderer/Rendering/QueryRenderCompositor.h"
#include "Shared/scope.h"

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

GlobalRenderContext::GlobalRenderContext(const QueryRenderManager& qrm,
                                         const GfxDriver::ShaderManager& shader_mgr,
                                         const size_t renderMemBytes,
                                         const size_t renderPolyCacheBytes,
                                         const uint32_t numSamples)
    : render_mgr_(qrm)
    , shader_mgr_(shader_mgr)
    , query_result_cache_(std::make_unique<QueryResultCache>())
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
  if (areCachesAndResourcesComplete()) {
    return;
  }

#ifdef HAVE_CUDA
  auto cuda_mgr = render_mgr_.getCudaMgr();
  CHECK(cuda_mgr);
  auto const& device_group = cuda_mgr->getDeviceGroup();
  unsigned int cuda_device_count;
  std::vector<CUdevice> cuda_devices(GfxDriver::g_max_num_render_devices);
  for (auto const& device_info : device_group) {
    DeviceContext::ContextGuard ctx_guard(nullptr, true);

    auto itr = gpu_data_map_.insert(std::make_unique<RootPerGpuData>(
        gfxDriver.createDeviceContext(device_info.uuid, device_info.cuda_id, shader_mgr_),
        shader_mgr_));

    auto& device_context = itr.first->get()->getDeviceContext();
    // Activate the GL context so we can verify only 1 cuda device is associated
    ctx_guard.activate(&device_context);

    // TODO(scb): Has this ever happened and how do we trigger it?
    auto cu_result = cuGLGetDevices(&cuda_device_count,
                                    cuda_devices.data(),
                                    GfxDriver::g_max_num_render_devices,
                                    CU_GL_DEVICE_LIST_ALL);
    CHECK(cuda_device_count == 1)
        << "Expected 1 compatible cuda device for each OpenGL context but found "
        << cuda_device_count;
    CHECK(cu_result != CUDA_ERROR_NO_DEVICE)
        << "Failed to get cuda device count for current OpenGL context on device "
        << device_info.uuid;
    CHECK_EQ(cuda_devices[0], device_info.cuda_id)
        << "Cuda ID mismatch for OpenGL context on device " << device_info.uuid;
  }
#else
  THROW_RUNTIME_EX("Rendering is currently not supported in Cuda disabled builds");
#endif

  ScopeGuard completeness_check = [this] {
    if (!areCachesAndResourcesComplete()) {
      // Log error and clean up partial initialization. Repeated requests will still fail
      // if memory is already exhausted.
      // TODO(scb) - many things, this is a stop gap
      LOG(ERROR) << "Render resources and caches incomplete, unable to render";
      clearGpuMemory();
    }
  };
  initCachesAndResources();
}

void GlobalRenderContext::initCachesAndResources() {
#ifdef HAVE_CUDA
  auto cuda_mgr = render_mgr_.getCudaMgr();
  // TODO: no cuda mode
  auto const& device_group = cuda_mgr->getDeviceGroup();

  RootPerGpuData* gpu_data;

  // deactivate renderer after initialization
  DeviceContext::ContextGuard ctx_guard(nullptr, true);

  // now build the global gpu resources. This is done after all contexts have been built
  // so we know what extensions are supported on all.
  for (auto const& device_info : device_group) {
    if (cuda_mgr) {
      // need to set a cuda context before creating gl/cuda interop buffers
      cuda_mgr->setContext(device_info.index);
    }

    auto itr = gpu_data_map_.find(device_info.cuda_id);
    CHECK(itr != gpu_data_map_.end());
    gpu_data = itr->get();

    CHECK(gpu_data->deviceContextPtr != nullptr);

    auto const& device_context = gpu_data->getDeviceContext();
    auto& rsrc_mgr = gpu_data->getResourceManager();
    DeviceContext::ContextGuard ctx_guard(&device_context, true);

    if (!compositor_ && device_group.size() > 1) {
      compositor_ = std::make_unique<QueryRenderCompositor>(
          *this,
          cuda_mgr,
          device_context,
          num_samples_,
          true,
          // TODO(croot): do depth testing/stenciling in the compositor.
          false,
          false);
    }

    // create a framebuffer for anti-aliasing.
    // If multi-sampling is enabled, this is used to blit the multi-sampled framebuffers
    // into Otherwise it's used to store the output of an anti-aliasing post-processing
    // pass

    // NOTE: the anti-aliasing framebuffer and smaa pass need to be built before the
    // compositor. This is because the aaFramebuffer and the smaa pass is used
    // by the EGL compositor when multi-sampling is enabled. This is because
    // the EGL compositor uses these resources to blit/sample multi-sampled textures
    // because the EGL compositor does not support multi-sampled textures
    gpu_data->aaFramebufferPtr =
        std::make_unique<QueryFramebuffer>(device_context, true, false, false, 1);

    gpu_data->smaaPassPtr = std::make_unique<QueryRenderSMAAPass>(
        device_context,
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
          device_context, true, true, true, num_samples_);
    }

    // TODO(croot): can make the query result buffer a unique ptr when the embedded data
    // is decoupled from the BaseQueryDataTableVBO class in QueryDataLayout.cpp and the
    // PerGpuData.vbo in that class is made into a pointer or reference.
    gpu_data->queryResultBufferPtr =
        (render_mem_bytes_
             ? std::make_shared<QueryResultVertexBuffer>(rsrc_mgr, render_mem_bytes_)
             : nullptr);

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

    gpu_data->accumExtentsMaterialsPtr = std::make_unique<AccumExtentsMaterials>();
    auto& materials = *gpu_data->accumExtentsMaterialsPtr;

    // TODO(scb): These can also just be stored as pre-baked spirv.
    {
      auto extents_builders =
          shader_mgr_.createBuilderVector({{"Rendering/fullScreenTriangle.vert"},
                                           {"Rendering/accumulatorTx_findExtents.frag"}});

      extents_builders[1]->prependTemplate("Rendering/accumulatorTx_singleValFunc.glsl");
      materials.textureExtents =
          rsrc_mgr.createMaterial("Accum Extents", extents_builders);

      auto stddev_builders =
          shader_mgr_.createBuilderVector({{"Rendering/fullScreenTriangle.vert"},
                                           {"Rendering/accumulatorTx_findStdDev.frag"}});

      stddev_builders[1]->prependTemplate("Rendering/accumulatorTx_singleValFunc.glsl");
      materials.textureStdDev = rsrc_mgr.createMaterial("Accum StdDev", stddev_builders);
    }
    {
      auto extents_builders =
          shader_mgr_.createBuilderVector({{"Rendering/fullScreenTriangle.vert"},
                                           {"Rendering/accumulatorTx_findExtents.frag"}});

      extents_builders[1]->prependTemplate("Rendering/accumulatorTx_arrayValFunc.glsl");
      materials.textureArrayExtents =
          rsrc_mgr.createMaterial("Accum Extents Array", extents_builders);

      auto stddev_builders =
          shader_mgr_.createBuilderVector({{"Rendering/fullScreenTriangle.vert"},
                                           {"Rendering/accumulatorTx_findStdDev.frag"}});

      stddev_builders[1]->prependTemplate("Rendering/accumulatorTx_arrayValFunc.glsl");
      materials.textureArrayStdDev =
          rsrc_mgr.createMaterial("Accum StdDev Array", stddev_builders);
    }
  }

  // now initialize the query caches now that everything's been initialized
  poly_cache_map_ =
      std::make_unique<SqlPolyQueryCacheMap>(*this, render_poly_cache_bytes_);
#endif  // HAVE_CUDA
}

bool GlobalRenderContext::areCachesAndResourcesComplete() const {
  // TODO(scb): Consider pushing this down into RootPerGpuData as an isComplete()
  // function. Leaving here for now since the GlobalRenderContext is doing the creation
  // of required bits (it has the knowledge of what completeness means)

  if (gpu_data_map_.empty()) {
    return false;
  } else {
    for (auto const& data : gpu_data_map_) {
      bool result = true;
      result = result && data->msFramebufferPtr;
      result = result && data->smaaPassPtr;
      result = result && data->pboPoolUIntPtr;
      result = result && data->pboPoolIntPtr;
      result = result && data->vboBufferPoolPtr;
      result = result && data->iboBufferPoolPtr;
      result = result && data->ssboBufferPoolPtr;
      result = result && data->indiboBufferPoolPtr;
      result = result && data->indvboBufferPoolPtr;
      if (!result) {
        return false;
      }
    }
  }
  return true;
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

  // clearing the hit-test cache here too because it doesn't make sense to hold on to
  // that cache after all the above is cleared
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
    distributed_compositor_ = std::make_unique<DistributedRenderBufferCompositor>(*fbo);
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
