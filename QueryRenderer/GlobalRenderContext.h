#pragma once

#include <memory>
#include <string>

#include <boost/noncopyable.hpp>

#include "GfxDriver/ShaderCompiler/Types.h"
#include "QueryRenderer/PerGpuData.h"

namespace QueryRenderer {

class SqlPolyQueryCacheMap;
class QueryResultCache;

class GlobalRenderContext : private boost::noncopyable {
 public:
  GlobalRenderContext(const QueryRenderManager& qrm,
                      const GfxDriver::ShaderManager& shader_mgr,
                      const size_t renderMemBytes,
                      const size_t renderPolyCacheBytes,
                      const uint32_t numSamples);
  ~GlobalRenderContext();

  // Handle lazy initialization
  void init(GfxDriver::DriverInstance& gfxDriver);

  // Clear memory resources
  void clearGpuMemory();
  void clearCpuMemory();

  // GpuId vs gpu_index:
  // Data can be referenced by physical GpuId or logical gpu_index (currently size_t)
  // GpuId is monotonically increasing 0 based index including ALL devices in the system,
  // even those not in use (e.g. start_gpu=1).
  // gpu_index is monotonically increasing index of just devices IN USE. So if num-gpus is
  // set to 1, gpu_index will always = 0 no matter how many devices are available.

  GpuId getStartGpuId() const;  // TODO(scb): deprecate

  inline RootPerGpuDataMap& getRootPerGpuData() { return gpu_data_map_; }
  inline const RootPerGpuDataMap& getRootPerGpuData() const { return gpu_data_map_; }

  // GpuData lookup using physical id
  RootPerGpuData& getGpuData(GpuId gpu_id) const;

  // GpuData lookup based on logical index
  GpuId getGpuId(size_t gpu_index) const;
  RootPerGpuData& getGpuDataFromIndex(size_t gpu_index) const;

  // System components
  const GfxDriver::ShaderManager& getShaderManager() const;
  const QueryRenderer& getRenderer() const;

  // Compositors
  QueryRenderCompositor* getMultiGpuCompositor() { return multi_gpu_compositor_.get(); }
  DistributedRenderBufferCompositor* getDistributedCompositor(
      const QueryRendererContext& ctx);

  GpuId getCompositorGpuId() const;
  inline size_t getRenderMemBytes() const { return render_mem_bytes_; }
  inline uint32_t getNumSamples() const { return num_samples_; }

  // Render targets
  // Ensure render targets can accomodate a render of width x height
  void prepareRenderTargets(const QueryRendererContext& render_context,
                            const std::set<GpuId>& used_gpus);

  inline uint32_t getRenderTargetWidth() const { return render_target_width_; }
  inline uint32_t getRenderTargetHeight() const { return render_target_height_; }

  // PolyCache
  bool hasPolyTableGpuCache(const std::string& tableName) const;
  bool hasPolyTableGpuCache(const std::string& tableName, const GpuId gpuId) const;
  bool hasPolyTableGpuCache(const std::string& tableName,
                            const std::string& sqlStr) const;
  bool hasPolyTableGpuCache(const std::string& tableName,
                            const std::string& sqlStr,
                            const GpuId gpuId) const;

  inline SqlPolyQueryCacheMap& getPolyCacheMap() {
    CHECK(poly_cache_map_);
    return *poly_cache_map_;
  }
  inline SqlPolyQueryCacheMap* getPolyCacheMapPtr() { return poly_cache_map_.get(); }
  inline const SqlPolyQueryCacheMap* getPolyCacheMapPtr() const {
    return poly_cache_map_.get();
  }
  inline QueryResultCache& getRenderQueryCacheMap() { return *query_result_cache_; }
  inline const QueryResultCache& getRenderQueryCacheMap() const {
    return *query_result_cache_;
  }

 private:
  const QueryRenderManager& render_mgr_;
  const GfxDriver::ShaderManager& shader_mgr_;
  RootPerGpuDataMap gpu_data_map_;
  QueryRenderCompositorUqPtr multi_gpu_compositor_;
  DistributedRenderBufferCompositorUqPtr distributed_compositor_;

  std::unique_ptr<QueryResultCache> query_result_cache_;
  std::unique_ptr<SqlPolyQueryCacheMap> poly_cache_map_;

  const size_t render_mem_bytes_;
  const size_t render_poly_cache_bytes_;

  const uint32_t num_samples_;

  // current size of framebuffers and dependent textures (accum pools, etc)
  uint32_t render_target_width_;
  uint32_t render_target_height_;

  void initCachesAndResources();
  bool areCachesAndResourcesComplete() const;
};

}  // namespace QueryRenderer
