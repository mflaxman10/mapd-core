#ifndef QUERYRENDERER_GLOBALRENDERCONTEXT_H_
#define QUERYRENDERER_GLOBALRENDERCONTEXT_H_

#include "PerGpuData.h"

namespace QueryRenderer {

class SqlPolyQueryCacheMap;
class QueryResultCache;

class GlobalRenderContext : private boost::noncopyable {
 public:
  GlobalRenderContext(const QueryRenderManager& qrm,
                      const int32_t numGpus,
                      const int32_t startGpu,
                      const size_t renderMemBytes,
                      const size_t renderPolyCacheBytes,
                      const uint32_t numSamples);
  ~GlobalRenderContext();

  // Handle lazy initialization
  void init(GfxDriver::DriverInstance& gfxDriver);

  // Clear memory resources
  void clearGpuMemory();
  void clearCpuMemory();

  // Gpu data
  GpuId getStartGpuId() const;
  inline RootPerGpuDataMap& getRootPerGpuData() { return gpu_data_map_; }
  inline const RootPerGpuDataMap& getRootPerGpuData() const { return gpu_data_map_; }
  inline RootPerGpuData* getGpuData(GpuId gpuId) const {
    auto itr = gpu_data_map_.find(gpuId);
    return itr != gpu_data_map_.end() ? (*itr).get() : nullptr;
  }

  const GfxDriver::ShaderManager& getShaderManager() const;
  const QueryRenderer& getRenderer() const;

  // Compositors
  QueryRenderCompositor* getCompositorPtr() { return compositor_.get(); }
  DistributedRenderBufferCompositor* getDistributedCompositor(
      const QueryRendererContext& ctx);

  GpuId getCompositorGpuId() const;
  inline size_t getRenderMemBytes() const { return render_mem_bytes_; }
  inline uint32_t getNumSamples() const { return num_samples_; }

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
  RootPerGpuDataMap gpu_data_map_;
  QueryRenderCompositorUqPtr compositor_;
  DistributedRenderBufferCompositorUqPtr distributed_compositor_;

  std::unique_ptr<QueryResultCache> query_result_cache_;
  std::unique_ptr<SqlPolyQueryCacheMap> poly_cache_map_;

  const int32_t num_gpus_;
  const int32_t start_gpu_;
  const size_t render_mem_bytes_;
  const size_t render_poly_cache_bytes_;
  const uint32_t num_samples_;

  bool isInitialized() const;
  void initCachesAndResources();
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_GLOBALRENDERCONTEXT_H_
