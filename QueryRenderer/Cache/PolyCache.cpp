#include "PolyCache.h"

#include "QueryRenderer/Data/BaseQueryDataTable.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/PerGpuData.h"

namespace QueryRenderer {

namespace {
template <typename T1, typename T2>
void inactivate_buffer(QueryBufferPool<T1>& bufferPool,
                       std::shared_ptr<T2>& buffer,
                       const bool deleteRsrc) {
  std::weak_ptr<T1> wkptr = std::dynamic_pointer_cast<T1>(buffer);
  buffer = nullptr;
  if (deleteRsrc) {
    bufferPool.deleteRsrc(wkptr);
  } else {
    bufferPool.setRsrcInactive(wkptr);
  }
}
}  // namespace

const std::chrono::milliseconds SqlPolyQueryCacheMap::max_resource_idle_time_ =
    std::chrono::milliseconds(300000);

size_t SqlPolyQueryCacheMap::inactivatePolyDataTableCaches(
    SqlPolyQueryCacheMap::PerGpuData& gpuData,
    BaseQueryPolyDataTable::PerGpuData& cacheBuffers,
    const bool deleteResource,
    const QueryVertexBuffer* polyTableVbo) {
  size_t num_bytes{};
  auto& root_per_gpu_data = gpuData.getRootPerGpuData();
  if ((!polyTableVbo || polyTableVbo != cacheBuffers.vbo.get()) && cacheBuffers.vbo) {
    // Handles the case where the vbos are stored per-sql. Also had to pay attention to
    // the unlikely case where one user would use the per-table caching approach and
    // another the per-sql way. The input polyTableVbo is a pointer to the per-table
    // cached vertex buffer, if it exists. If the polyTableVbo is null or it doesn't equal
    // the per-sql vbo, then we know this particular set of cached buffers is the per-sql
    // way, so delete the vbo here.
    num_bytes += cacheBuffers.vbo->getNumUsedBytes();
    inactivate_buffer(
        root_per_gpu_data.getVboBufferPool(), cacheBuffers.vbo, deleteResource);
  }
  if (cacheBuffers.ssbo) {
    num_bytes += cacheBuffers.ssbo->getNumUsedBytes();
    inactivate_buffer(
        root_per_gpu_data.getSsboBufferPool(), cacheBuffers.ssbo, deleteResource);
  }

  if (cacheBuffers.ivbo_lines) {
    num_bytes += cacheBuffers.ivbo_lines->getNumUsedBytes();
    inactivate_buffer(
        root_per_gpu_data.getIndVboBufferPool(), cacheBuffers.ivbo_lines, deleteResource);
  }

  if (cacheBuffers.ivbo_polys) {
    num_bytes += cacheBuffers.ivbo_polys->getNumUsedBytes();
    inactivate_buffer(
        root_per_gpu_data.getIndVboBufferPool(), cacheBuffers.ivbo_polys, deleteResource);
  }

  if (cacheBuffers.ivbo_bounds) {
    num_bytes += cacheBuffers.ivbo_bounds->getNumUsedBytes();
    inactivate_buffer(root_per_gpu_data.getIndVboBufferPool(),
                      cacheBuffers.ivbo_bounds,
                      deleteResource);
  }

  return num_bytes;
}

size_t SqlPolyQueryCacheMap::inactivatePolyDataTable(
    SqlPolyQueryCacheMap::PerGpuData& gpuData,
    SqlQueryPolyDataTableCache& sqlPolyDataTable,
    const bool deleteResource,
    const QueryVertexBuffer* polyTableVbo) {
  size_t rtn{};
  if (!sqlPolyDataTable.isEmpty()) {
    auto& cache_buffers = sqlPolyDataTable.getQueryBuffers(gpuData.getGpuId());
    rtn = inactivatePolyDataTableCaches(
        gpuData, cache_buffers, deleteResource, polyTableVbo);
  }
  sqlPolyDataTable.clear();
  return rtn;
}

size_t SqlPolyQueryCacheMap::inactivatePolyVertCache(
    SqlPolyQueryCacheMap::PerGpuData& gpuData,
    PolyVertCache& polyVertCache,
    const bool deleteResource) {
  size_t num_bytes{};
  for (auto& item : polyVertCache.sql_cache_map) {
    auto ptr = item.sql_poly_data_table_ptr;
    CHECK(ptr);
    num_bytes +=
        inactivatePolyDataTable(gpuData, *ptr, deleteResource, polyVertCache.vbo.get());
  }
  polyVertCache.sql_cache_map.clear();

  if (polyVertCache.vbo && polyVertCache.vbo.use_count() == 2) {
    num_bytes += polyVertCache.vbo->getNumUsedBytes();
    inactivate_buffer(gpuData.getRootPerGpuData().getVboBufferPool(),
                      polyVertCache.vbo,
                      deleteResource);
  }

  return num_bytes;
}

bool SqlPolyQueryCacheMap::cleanOldCachesToMakeRoom(
    SqlPolyQueryCacheMap::PerGpuData& gpuData,
    PolyCacheMap& polyTableMap,
    const size_t maxNumBytes,
    const std::chrono::milliseconds& cutoffTime,
    const std::string* polyTableNameToKeep,
    const bool force) {
  if (!force && gpuData.total_cached_used_bytes <= maxNumBytes) {
    return true;
  }
  auto diff = gpuData.total_cached_used_bytes - maxNumBytes;

  size_t num_bytes{};
  std::vector<PolyCacheMap::iterator> poly_caches;
  std::unordered_map<
      SqlCache_by_lastTime*,
      std::pair<PolyVertCache*, std::vector<SqlCache_by_lastTime::iterator>>>
      sql_caches;
  for (auto polycacheitr = gpuData.poly_cache_map.begin();
       polycacheitr != gpuData.poly_cache_map.end();
       ++polycacheitr) {
    if ((!polyTableNameToKeep ||
         *polyTableNameToKeep != (*polycacheitr)->poly_table_name) &&
        (*polycacheitr)->getLastUpdateTime() < cutoffTime) {
      num_bytes += (*polycacheitr)->total_used_bytes;
      poly_caches.push_back(polycacheitr);
    } else {
      auto& sqlLookup = (*polycacheitr)->sql_cache_map.get<CacheLastUsedTimeTag>();
      for (auto sql_cache_itr = sqlLookup.begin(); sql_cache_itr != sqlLookup.end();
           ++sql_cache_itr) {
        if (sql_cache_itr->last_used_time < cutoffTime) {
          num_bytes += sql_cache_itr->total_used_bytes;
          auto sql_cache_ptr_itr = sql_caches.find(&sqlLookup);
          if (sql_cache_ptr_itr == sql_caches.end()) {
            auto insertpair = sql_caches.emplace(
                std::piecewise_construct,
                std::forward_as_tuple(&sqlLookup),
                std::forward_as_tuple(std::piecewise_construct,
                                      std::forward_as_tuple(polycacheitr->get()),
                                      std::forward_as_tuple()));
            CHECK(insertpair.second);
            sql_cache_ptr_itr = insertpair.first;
          }
          sql_cache_ptr_itr->second.second.push_back(sql_cache_itr);
          if (!force && num_bytes >= diff) {
            break;
          }
        } else {
          break;
        }
      }
    }
    if (!force && num_bytes >= diff) {
      break;
    }
  }

  if (force || num_bytes >= diff) {
    if (poly_caches.size() || sql_caches.size()) {
      GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpuData.getDeviceContext(), true);
      num_bytes = 0;
      for (auto& itr : poly_caches) {
        auto items = polyTableMap.equal_range((*itr)->poly_table_name);
        for (auto range_itr = items.first; range_itr != items.second; ++range_itr) {
          if ((*range_itr)->per_gpu_data == &gpuData) {
            polyTableMap.erase(range_itr);
            break;
          }
        }
        num_bytes += inactivatePolyVertCache(gpuData, **itr, true);

        LOG_IF(INFO, num_bytes > 0)
            << "Purging all poly caches on gpu " << gpuData.getGpuId()
            << " for table: " << (*itr)->poly_table_name << " clearing up " << num_bytes
            << " bytes. All caches have been idle for too long.";

        gpuData.poly_cache_map.erase(itr);
      }

      for (auto& itr : sql_caches) {
        for (auto& sqlitr : itr.second.second) {
          auto ptr = sqlitr->sql_poly_data_table_ptr;
          CHECK(ptr);
          auto sql_num_bytes =
              inactivatePolyDataTable(gpuData, *ptr, true, itr.second.first->vbo.get());
          LOG_IF(INFO, sql_num_bytes > 0)
              << "Purging poly cache: " << ptr->getSqlQueryStrRef() << " on gpu "
              << gpuData.getGpuId() << ". Clearing up " << sql_num_bytes
              << " bytes. Cache has been idle too long.";
          CHECK(sql_num_bytes <= itr.second.first->total_used_bytes);
          itr.first->erase(sqlitr);
          itr.second.first->total_used_bytes -= sql_num_bytes;
          num_bytes += sql_num_bytes;
        }
      }
      CHECK_LE(num_bytes, gpuData.total_cached_used_bytes);
      CHECK_LE(gpuData.total_cached_used_bytes, gpuData.total_used_bytes);
      gpuData.total_cached_used_bytes -= num_bytes;
      gpuData.total_used_bytes -= num_bytes;
    }
    return true;
  }
  return false;
}

void SqlPolyQueryCacheMap::clearOverflowBuffers(SqlPolyQueryCacheMap::PerGpuData& gpuData,
                                                PolyCacheMap& polyTableMap) {
  size_t num_bytes{};
  for (auto& item : gpuData.overflow_poly_map) {
    GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpuData.getDeviceContext(), true);
    num_bytes += inactivatePolyVertCache(gpuData, *item, false);
    PolyCache_by_ptr& polyLookup = polyTableMap.get<CachePolyPtrTag>();
    if (polyLookup.erase(item)) {
      auto itr = gpuData.poly_cache_map.find(item->poly_table_name);
      if (itr != gpuData.poly_cache_map.end()) {
        polyTableMap.insert(*itr);
      }
    }
  }
  gpuData.overflow_poly_map.clear();
  CHECK_LE(num_bytes, gpuData.total_used_bytes);
  gpuData.total_used_bytes -= num_bytes;
}

SqlPolyQueryCacheMap::SqlPolyQueryCacheMap(GlobalRenderContext& globalContext,
                                           const size_t maxCacheBytes)
    : global_context_(globalContext), max_cache_bytes_(maxCacheBytes) {
  for (auto& item : globalContext.getRootPerGpuData()) {
    poly_caches_.emplace(std::piecewise_construct,
                         std::forward_as_tuple(item->getGpuId()),
                         std::forward_as_tuple(*item));
  }
}

GpuId SqlPolyQueryCacheMap::getGpuIdForPolyCache(const std::string& polyTableName,
                                                 const OptionalStr& queryStr) {
  // clear out any old unused caches
  std::chrono::milliseconds cutoff_time = getCurrentTimeMS() - max_resource_idle_time_;
  for (auto& item : poly_caches_) {
    cleanOldCachesToMakeRoom(item.second,
                             poly_table_map_,
                             max_cache_bytes_,
                             cutoff_time,
                             queryStr ? nullptr : &polyTableName,
                             true);
  }

  PerGpuData* gpu_data = nullptr;
  auto range = poly_table_map_.equal_range(polyTableName);
  if (range.first != poly_table_map_.end()) {
    if (!queryStr) {
      for (auto range_itr = range.first; range_itr != range.second; ++range_itr) {
        if ((*range_itr)->vbo) {
          gpu_data = (*range_itr)->per_gpu_data;
          break;
        }
      }
    } else {
      for (auto range_itr = range.first; range_itr != range.second; ++range_itr) {
        auto& sql_lookup = (*range_itr)->sql_cache_map.get<CacheSqlTag>();
        if (sql_lookup.find(*queryStr) != sql_lookup.end()) {
          gpu_data = (*range_itr)->per_gpu_data;
          break;
        }
      }
    }
  }
  if (!gpu_data) {
    // find gpu id to use for this new cache
    // TODO(croot): query for avail mem on each gpu?
    decltype(poly_caches_)::iterator per_gpu_itr;
    if (poly_caches_.size() == 1) {
      per_gpu_itr = poly_caches_.begin();
    } else {
      per_gpu_itr = std::min_element(
          poly_caches_.begin(), poly_caches_.end(), [](auto& item1, auto& item2) {
            return item1.second.total_used_bytes < item2.second.total_used_bytes;
          });
    }
    CHECK(per_gpu_itr != poly_caches_.end());
    gpu_data = &(per_gpu_itr->second);
  }
  CHECK(gpu_data);
  return gpu_data->getGpuId();
}

namespace {
struct AbstractBufferCache {
  AbstractBufferCache(const ssize_t in_num_bytes,
                      SqlQueryPolyDataTableCache* in_sql_poly_cache)
      : num_bytes(in_num_bytes), sql_poly_cache(in_sql_poly_cache) {}
  virtual ~AbstractBufferCache() {}
  virtual bool hasCurrBuffer() const = 0;
  virtual int64_t currBufferSize() const = 0;
  virtual void create() = 0;
  virtual void rebuild() = 0;
  virtual void release() = 0;

  const ssize_t num_bytes;
  SqlQueryPolyDataTableCache* sql_poly_cache;
};

template <typename ResultBufferT>
struct UpdateBufferCache : public AbstractBufferCache {
  using buffer_type = typename ResultBufferT::base_buffer_type;
  std::shared_ptr<buffer_type>& buffer;
  QueryBufferPool<ResultBufferT>& buffer_pool;
  UpdateBufferCache(const ssize_t in_num_bytes,
                    SqlQueryPolyDataTableCache* in_sql_poly_cache,
                    std::shared_ptr<buffer_type>& in_buffer,
                    QueryBufferPool<ResultBufferT>& in_buffer_pool)
      : AbstractBufferCache(in_num_bytes, in_sql_poly_cache)
      , buffer(in_buffer)
      , buffer_pool(in_buffer_pool) {}
  ~UpdateBufferCache() override {}
  bool hasCurrBuffer() const final { return buffer != nullptr; }
  int64_t currBufferSize() const final {
    return (buffer ? buffer->getNumUsedBytes() : 0);
  }
  void create() final { buffer = buffer_pool.getInactiveRsrc(num_bytes).lock(); }
  void rebuild() final { buffer->rebuild(num_bytes); }
  void release() final {
    if (buffer) {
      inactivate_buffer(buffer_pool, buffer, true);
      buffer.reset();
    }
  }
};

/*
 * specializations
 */
template <>
void UpdateBufferCache<QueryResultShaderStorageBuffer>::release() {
  if (buffer) {
    inactivate_buffer(buffer_pool, buffer, true);
    buffer.reset();
    sql_poly_cache->unsetSsboLayout();
  }
}

template <>
void UpdateBufferCache<QueryResultVertexBuffer>::release() {
  // not deleting/releasing back to pool, because all references would need to be deleted
  // This ensures all references get a zero-length buffer
  if (buffer) {
    buffer->rebuild(0);
  }
  sql_poly_cache->unsetVboLayout();
}

}  // namespace

void SqlPolyQueryCacheMap::updateCache(
    const GpuId gpuId,
    const std::string& polyTableName,
    const std::string& queryStr,
    const std::shared_ptr<ResultSet>& resultPtr,
    const std::shared_ptr<RowSetMemoryOwner>& rowSetMemOwnerPtr,
    const bool couldRunInSitu,
    const PolyTableByteData& initTableData,
    const QueryDataLayoutShPtr& vertLayoutPtr,
    const QueryDataLayoutShPtr& ssboLayoutPtr,
    const bool useLegacyCache) {
  auto gpu_itr = poly_caches_.find(gpuId);
  CHECK(gpu_itr != poly_caches_.end());
  auto& gpu_data = gpu_itr->second;
  auto& root_gpu_data = gpu_data.getRootPerGpuData();

  auto range = poly_table_map_.equal_range(polyTableName);
  auto vbo_num_bytes = std::max(initTableData.numVertBytes, 0L);
  auto unique_num_bytes = static_cast<size_t>(
      std::max(initTableData.numDataBytes, 0L) +
      std::max(initTableData.numLineLoopBytes, 0L) +
      std::max(initTableData.numPolyBytes, 0L) +
      std::max(initTableData.numBoundsBytes, 0L) + (useLegacyCache ? 0L : vbo_num_bytes));
  auto total_num_bytes = static_cast<size_t>(
      unique_num_bytes +
      (useLegacyCache ? std::max(initTableData.numVertBytes, 0L) : 0L));

  PolyVertCache* poly_cache = nullptr;
  SqlQueryPolyDataTableCache* sql_poly_cache = nullptr;
  PolySqlCacheMap::iterator sql_itr;

  bool use_cache_buffers = true;

  auto range_itr = range.first;
  for (; range_itr != range.second; ++range_itr) {
    if ((*range_itr)->per_gpu_data == &gpu_data) {
      break;
    }
  }
  if (range_itr == poly_table_map_.end()) {
    RUNTIME_EX_ASSERT(vertLayoutPtr,
                      "Cannot create a poly query cache for table " + polyTableName +
                          " without a vertex layout ptr");

    if (gpu_data.total_cached_used_bytes + total_num_bytes > max_cache_bytes_) {
      use_cache_buffers = false;
      LOG(INFO) << "Cannot cache " << total_num_bytes << " bytes ("
                << (useLegacyCache ? total_num_bytes - unique_num_bytes
                                   : initTableData.numVertBytes)
                << " for vbo/ibo) for poly query: " << queryStr << " on gpu " << gpuId
                << ". There is currently " << gpu_data.total_cached_used_bytes << " of "
                << max_cache_bytes_ << " total bytes used in the poly cache.";
    }

    PolyCacheMap* poly_cache_map_to_use;
    if (use_cache_buffers) {
      poly_cache_map_to_use = &(gpu_data.poly_cache_map);
    } else {
      poly_cache_map_to_use = &(gpu_data.overflow_poly_map);
    }

    auto poly_emplace_itr = poly_cache_map_to_use->emplace(
        std::make_shared<PolyVertCache>(&gpu_data, polyTableName, !use_cache_buffers));
    CHECK(poly_emplace_itr.second);
    auto insert_rtn = poly_table_map_.insert(*(poly_emplace_itr.first));
    CHECK(insert_rtn.second);
    poly_cache = (*(poly_emplace_itr.first)).get();
    auto sql_emplace_itr = poly_cache->sql_cache_map.emplace(
        std::make_shared<SqlQueryPolyDataTableCache>(global_context_,
                                                     polyTableName,
                                                     queryStr,
                                                     resultPtr,
                                                     rowSetMemOwnerPtr,
                                                     couldRunInSitu));
    CHECK(sql_emplace_itr.second);
    sql_itr = sql_emplace_itr.first;

    LOG_IF(INFO, use_cache_buffers)
        << "Caching " << total_num_bytes << " bytes ("
        << (useLegacyCache ? total_num_bytes - unique_num_bytes
                           : initTableData.numVertBytes)
        << " for vbo/ibo) for poly query: " << queryStr << " on gpu " << gpuId;
  } else {
    PolyCache_by_ptr& cache_poly_lookup = gpu_data.poly_cache_map.get<CachePolyPtrTag>();
    PolyCache_by_ptr& overflow_poly_lookup =
        gpu_data.overflow_poly_map.get<CachePolyPtrTag>();

    auto cache_itr = cache_poly_lookup.find(*range_itr);
    auto overflow_itr = overflow_poly_lookup.find(*range_itr);
    decltype(cache_itr)* itr_to_use = &cache_itr;
    use_cache_buffers = (cache_itr != cache_poly_lookup.end());
    if (!use_cache_buffers) {
      CHECK(overflow_itr != overflow_poly_lookup.end() && (*range_itr)->is_overflow);
      itr_to_use = &overflow_itr;
    }

    poly_cache = (*itr_to_use)->get();
    auto sqlmap = &poly_cache->sql_cache_map;

    SqlCache_by_sql* sql_lookup = &(sqlmap->get<CacheSqlTag>());
    auto sql_cache_itr = sql_lookup->find(queryStr);
    if (sql_cache_itr == sql_lookup->end()) {
      if (use_cache_buffers &&
          gpu_data.total_cached_used_bytes + unique_num_bytes > max_cache_bytes_) {
        use_cache_buffers = false;

        if (overflow_itr == overflow_poly_lookup.end()) {
          auto poly_emplace_itr = gpu_data.overflow_poly_map.emplace(
              std::make_shared<PolyVertCache>(&gpu_data, polyTableName, true));
          CHECK(poly_emplace_itr.second);
          (*poly_emplace_itr.first)->vbo = poly_cache->vbo;
          (*poly_emplace_itr.first)->ibo = poly_cache->ibo;
          poly_cache = poly_emplace_itr.first->get();
        } else {
          poly_cache = overflow_itr->get();
        }
        sqlmap = &poly_cache->sql_cache_map;
        sql_lookup = &(sqlmap->get<CacheSqlTag>());
        CHECK(sql_lookup->find(queryStr) == sql_lookup->end());

        LOG(INFO) << "Cannot cache an additional " << unique_num_bytes
                  << " bytes for query " << queryStr << " on gpu " << gpuId
                  << ". There is currently " << gpu_data.total_cached_used_bytes << " of "
                  << max_cache_bytes_
                  << " total bytes used in the poly cache. (NOTE: the entire cache for "
                     "the query requires "
                  << total_num_bytes << " bytes)";
      }

      auto sql_emplace_itr =
          sqlmap->emplace(std::make_shared<SqlQueryPolyDataTableCache>(global_context_,
                                                                       polyTableName,
                                                                       queryStr,
                                                                       resultPtr,
                                                                       rowSetMemOwnerPtr,
                                                                       couldRunInSitu));
      CHECK(sql_emplace_itr.second);
      sql_itr = sql_emplace_itr.first;

      LOG_IF(INFO, use_cache_buffers)
          << "Caching " << unique_num_bytes << " bytes for poly query: " << queryStr
          << " on gpu " << gpuId;
    } else {
      sql_lookup->modify(sql_cache_itr, ChangeLastUsedTime());
      sql_itr = sqlmap->project<CachePtrTag>(sql_cache_itr);
    }
  }

  sql_poly_cache = sql_itr->sql_poly_data_table_ptr.get();
  CHECK(poly_cache && sql_poly_cache);

  auto cached_buffers = &(sql_poly_cache->setUsedGpu(root_gpu_data));
  CHECK(cached_buffers &&
        (!cached_buffers->vbo || cached_buffers->vbo == poly_cache->vbo));

  enum BufferType { kVBO = 0, kSSBO, kIVBO_Lines, kIVBO_Polys, kIVBO_Bounds, kEnd };
  std::array<std::unique_ptr<AbstractBufferCache>, 5> buffer_caches = {
      std::make_unique<UpdateBufferCache<QueryResultVertexBuffer>>(  // VBO
          initTableData.numVertBytes,
          sql_poly_cache,
          useLegacyCache ? poly_cache->vbo : cached_buffers->vbo,
          root_gpu_data.getVboBufferPool()),
      std::make_unique<UpdateBufferCache<QueryResultShaderStorageBuffer>>(  // SSBO
          initTableData.numDataBytes,
          sql_poly_cache,
          cached_buffers->ssbo,
          root_gpu_data.getSsboBufferPool()),
      std::make_unique<UpdateBufferCache<QueryResultIndirectVbo>>(  // IVBO_LINES
          initTableData.numLineLoopBytes,
          sql_poly_cache,
          cached_buffers->ivbo_lines,
          root_gpu_data.getIndVboBufferPool()),
      std::make_unique<UpdateBufferCache<QueryResultIndirectVbo>>(  // IVBO_POLYS
          initTableData.numPolyBytes,
          sql_poly_cache,
          cached_buffers->ivbo_polys,
          root_gpu_data.getIndVboBufferPool()),
      std::make_unique<UpdateBufferCache<QueryResultIndirectVbo>>(  // IVBO_BOUNDS
          initTableData.numBoundsBytes,
          sql_poly_cache,
          cached_buffers->ivbo_bounds,
          root_gpu_data.getIndVboBufferPool())};

  auto curr_unique_num_bytes = sql_itr->total_used_bytes;
  auto curr_num_bytes =
      (useLegacyCache ? buffer_caches[BufferType::kVBO]->currBufferSize() : 0L) +
      curr_unique_num_bytes;

  for (int i = 0; i < BufferType::kEnd; ++i) {
    if (buffer_caches[i]->num_bytes < 0) {
      auto bytes = buffer_caches[i]->currBufferSize();
      total_num_bytes += bytes;
      unique_num_bytes += (!useLegacyCache || i > BufferType::kVBO ? bytes : 0);
    }
  }

  int64_t unique_byte_diff = static_cast<int64_t>(unique_num_bytes) -
                             static_cast<int64_t>(curr_unique_num_bytes);
  int64_t total_byte_diff =
      static_cast<int64_t>(total_num_bytes) - static_cast<int64_t>(curr_num_bytes);

  if (use_cache_buffers &&
      gpu_data.total_cached_used_bytes + total_byte_diff > max_cache_bytes_) {
    // If we reach here it means that the poly table and query are found in the cache,
    // but its buffers are being resized for some reason (i.e. the verts changed or
    // something) causing a resize event, and the buffer resize exceeds the cache limit.
    THROW_RUNTIME_EX("Resizing poly buffers not supported yet");
    use_cache_buffers = false;
  }

  auto update_buffer_cache = [&gpu_data, &poly_cache, &use_cache_buffers](
                                 AbstractBufferCache& buffer_cache) {
    int64_t byte_diff = 0;
    if (buffer_cache.num_bytes > 0) {
      if (!buffer_cache.hasCurrBuffer()) {
        buffer_cache.create();
        byte_diff = buffer_cache.num_bytes;
      } else {
        byte_diff =
            static_cast<int64_t>(buffer_cache.num_bytes) - buffer_cache.currBufferSize();
        buffer_cache.rebuild();
      }
    } else if (buffer_cache.num_bytes == 0) {
      byte_diff = -buffer_cache.currBufferSize();
      buffer_cache.release();
    }
    gpu_data.total_used_bytes += byte_diff;
    if (use_cache_buffers) {
      gpu_data.total_cached_used_bytes += byte_diff;
      poly_cache->total_used_bytes += byte_diff;
    }
    return byte_diff;
  };

  GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), true);

  int64_t accum_byte_diff = 0;
  for (int i = 0; i < BufferType::kEnd; ++i) {
    accum_byte_diff += update_buffer_cache(*buffer_caches[i]);
    if (i == BufferType::kVBO) {
      if (useLegacyCache) {
        if (poly_cache->vbo) {
          if (vertLayoutPtr) {
            poly_cache->vbo->setQueryDataLayout(
                vertLayoutPtr, initTableData.numVertBytes, 0);
          }
          sql_poly_cache->setVboLayout(
              vertLayoutPtr ? vertLayoutPtr : poly_cache->vbo->getQueryDataLayout());
        }
        if (cached_buffers->vbo && cached_buffers->vbo != poly_cache->vbo) {
          // This is an edge case where a new vbo/ibo for a poly table is used. However,
          // this could be problematic because any VAOs that are used for rendering that
          // are using the old vbo/ibo are not notified of this switch and therefore not
          // rebuilt. If a new VAO isn't rebuilt, you could either be using the old
          // vbo/ibo in the render, or an error could be thrown when trying to render from
          // the old vao. I don't think this case should ever happen since the ptrs in
          // cachedBuffer should always be in sync with the polyCache ptrs. However, if
          // this is indeed an edge-case that needs handling, it could be problematic
          // because we have to somehow dirty the buffers in cachedBuffers, but when would
          // that dirty flag be unset? Could not do it here. It would have to be after the
          // buffers are used for rendering. Where to do that is not exactly straight
          // forward. There are places we can do that (in QueryRenderManager.cpp), but
          // it's not worth pursuing right now unless we find out that this is indeed an
          // edge-case needing a resolution.
          LOG(WARNING)
              << "A new vbo buffer: " << std::hex << poly_cache->vbo.get()
              << " is replacing the vbo: " << cached_buffers->vbo.get()
              << " for the poly table \"" << polyTableName
              << "\". This may not properly rebuild any VAOs referencing the vbo "
                 "that is being replaced.";
        }
        cached_buffers->vbo = poly_cache->vbo;
      } else if (vertLayoutPtr) {
        if (cached_buffers->vbo) {
          cached_buffers->vbo->setQueryDataLayout(
              vertLayoutPtr, initTableData.numVertBytes, 0);
        }
        sql_poly_cache->setVboLayout(vertLayoutPtr);
      }
    } else if (i == BufferType::kSSBO) {
      if (ssboLayoutPtr) {
        if (cached_buffers->ssbo) {
          cached_buffers->ssbo->setQueryDataLayout(
              ssboLayoutPtr, initTableData.numDataBytes, 0);
        }
        sql_poly_cache->setSsboLayout(ssboLayoutPtr);
      }
    }
  }

  // NOTE: managing the counts here can be dangerous if the underlying
  // buffers are changed externally somewhere. Currently there's no where
  // in the code that does this other than here, but if it does happen
  // at some point, then this can get out of sync quick.
  CHECK_EQ(total_byte_diff, accum_byte_diff);
  poly_cache->sql_cache_map.modify(sql_itr, ChangeTotalUsedBytes(unique_byte_diff));
  if (use_cache_buffers) {
    LOG_IF(INFO, total_byte_diff)
        << "Poly cache on gpu " << gpuId << " now using "
        << gpu_data.total_cached_used_bytes << " of " << max_cache_bytes_ << " bytes.";
  }
}

void SqlPolyQueryCacheMap::clearOverflowBuffers() {
  for (auto& item : poly_caches_) {
    clearOverflowBuffers(item.second, poly_table_map_);
  }
}

void SqlPolyQueryCacheMap::deleteCache(const std::string& polyTableName,
                                       const OptionalStr& queryStr) {
  auto range = poly_table_map_.equal_range(polyTableName);
  if (range.first == poly_table_map_.end()) {
    return;
  }

  // using a next_itr here as a look-ahead so we always have a valid itr to look at
  // since the range_itr can be erased, and therefore invalidated
  auto next_itr = range.first;
  for (auto range_itr = next_itr++; range_itr != range.second; range_itr = next_itr++) {
    bool delete_poly_table_cache = true;
    auto gpu_ptr = (*range_itr)->per_gpu_data;
    CHECK(gpu_ptr) << polyTableName << " " << poly_table_map_.count(polyTableName);
    size_t num_bytes{};
    if (queryStr) {
      SqlCache_by_sql& sql_lookup = (*range_itr)->sql_cache_map.get<CacheSqlTag>();
      auto sql_itr = sql_lookup.find(*queryStr);
      if (sql_itr == sql_lookup.end()) {
        continue;
      }

      // Check to see if there's only one sql cache left for this poly table on this gpu.
      // If that's the case, we can delete the entire poly table cache for that gpu.
      if (sql_lookup.size() > 1) {
        CHECK(sql_itr->sql_poly_data_table_ptr);
        num_bytes = inactivatePolyDataTable(
            *gpu_ptr, *sql_itr->sql_poly_data_table_ptr, true, (*range_itr)->vbo.get());
        LOG_IF(INFO, num_bytes > 0)
            << "Purging poly caches for query: " << *queryStr << " on gpu "
            << gpu_ptr->getGpuId() << ". Clearing up " << num_bytes << " bytes.";
        CHECK(num_bytes == sql_itr->total_used_bytes &&
              num_bytes <= (*range_itr)->total_used_bytes);
        sql_lookup.erase(sql_itr);
        (*range_itr)->total_used_bytes -= num_bytes;

        // set flag to not delete the entire poly table cache for this gpu since there are
        // additional sql caches remaining
        delete_poly_table_cache = false;
      }
    }

    if (delete_poly_table_cache) {
      num_bytes = inactivatePolyVertCache(*gpu_ptr, **range_itr, true);
      LOG_IF(INFO, num_bytes > 0)
          << "Purging poly caches for all queryies for table: " << polyTableName
          << " on gpu " << gpu_ptr->getGpuId() << ". Clearing up " << num_bytes
          << " bytes.";
      poly_table_map_.erase(range_itr);
      auto gpu_range = gpu_ptr->poly_cache_map.equal_range(polyTableName);
      gpu_ptr->poly_cache_map.erase(gpu_range.first, gpu_range.second);
    }

    CHECK_LE(gpu_ptr->total_cached_used_bytes, gpu_ptr->total_used_bytes);
    LOG_IF(WARNING, num_bytes > gpu_ptr->total_cached_used_bytes)
        << "Found out-of-sync cache state on gpu " << gpu_ptr->getGpuId()
        << ". Trying to clear " << num_bytes << " bytes but the cache state has "
        << gpu_ptr->total_cached_used_bytes << " of " << gpu_ptr->total_used_bytes
        << " bytes used. Re-setting used bytes to 0.";
    num_bytes = std::min(num_bytes, gpu_ptr->total_cached_used_bytes);
    gpu_ptr->total_cached_used_bytes -= num_bytes;
    gpu_ptr->total_used_bytes -= num_bytes;
  }
}

std::tuple<bool,
           SqlPolyQueryCacheMap::PolyCacheMap::iterator,
           SqlPolyQueryCacheMap::SqlCache_by_sql::iterator>
SqlPolyQueryCacheMap::getSqlItr(const SqlPolyQueryCacheMap::PolyCacheMap& polyMap,
                                const std::string& polyTableName,
                                const std::string& queryStr) {
  auto poly_itr = polyMap.find(polyTableName);
  if (poly_itr == polyMap.end()) {
    return std::make_tuple(false, poly_itr, SqlCache_by_sql::iterator());
  }

  auto& sql_lookup = (*poly_itr)->sql_cache_map.get<CacheSqlTag>();
  auto sql_itr = sql_lookup.find(queryStr);
  return std::make_tuple(sql_itr != sql_lookup.end(), poly_itr, sql_itr);
}

std::tuple<bool,
           SqlPolyQueryCacheMap::PolyCacheMap::iterator,
           SqlPolyQueryCacheMap::SqlCache_by_sql::iterator>
SqlPolyQueryCacheMap::getSqlItr(const SqlPolyQueryCacheMap::PerGpuData* gpuData,
                                const std::string& polyTableName,
                                const std::string& queryStr) {
  auto rtn = getSqlItr(gpuData->poly_cache_map, polyTableName, queryStr);
  if (std::get<0>(rtn)) {
    return rtn;
  }
  return getSqlItr(gpuData->overflow_poly_map, polyTableName, queryStr);
}

PolyTableByteData SqlPolyQueryCacheMap::getPolyBufferByteData(
    GpuId gpuId,
    const std::string& polyTableName,
    const std::string& queryStr) const {
  auto itr = poly_caches_.find(gpuId);
  RUNTIME_EX_ASSERT(itr != poly_caches_.end(),
                    "Cannot find poly cached data for gpuId " + std::to_string(gpuId));

  bool found;
  PolyCacheMap::iterator poly_itr;
  SqlCache_by_sql::iterator sql_itr;
  std::tie(found, poly_itr, sql_itr) = getSqlItr(&(itr->second), polyTableName, queryStr);
  RUNTIME_EX_ASSERT(found,
                    "Cannot find poly cached data for table " + polyTableName +
                        " with sql " + queryStr);

  return sql_itr->sql_poly_data_table_ptr->getPolyBufferByteData(gpuId);
}

PolyTableDataInfo SqlPolyQueryCacheMap::getPolyBufferData(
    GpuId gpuId,
    const std::string& polyTableName,
    const std::string& queryStr) const {
  auto itr = poly_caches_.find(gpuId);
  RUNTIME_EX_ASSERT(itr != poly_caches_.end(),
                    "Cannot find poly cached data for gpuId " + std::to_string(gpuId));

  bool found;
  PolyCacheMap::iterator poly_itr;
  SqlCache_by_sql::iterator sql_itr;
  std::tie(found, poly_itr, sql_itr) = getSqlItr(&(itr->second), polyTableName, queryStr);
  RUNTIME_EX_ASSERT(found,
                    "Cannot find poly cached data for table " + polyTableName +
                        " with sql " + queryStr);

  return sql_itr->sql_poly_data_table_ptr->getPolyBufferData(gpuId);
}

PolyTableLayoutInfo SqlPolyQueryCacheMap::getPolyBufferLayoutData(
    const std::string& polyTableName,
    const std::string& queryStr) const {
  bool found{false};
  PolyCacheMap::iterator polyitr;
  SqlCache_by_sql::iterator sqlitr;

  auto range = poly_table_map_.equal_range(polyTableName);
  for (auto range_itr = range.first; range_itr != range.second; ++range_itr) {
    std::tie(found, polyitr, sqlitr) =
        getSqlItr((*range_itr)->per_gpu_data, polyTableName, queryStr);

    if (found) {
      return sqlitr->sql_poly_data_table_ptr->getPolyBufferLayoutData();
    }
  }

  THROW_RUNTIME_EX("Cannot find poly cached data for table " + polyTableName +
                   " with sql \"" + queryStr + "\"");
  return PolyTableLayoutInfo();
}

PolyCudaHandles SqlPolyQueryCacheMap::getCudaHandlesPreQuery(
    GpuId gpuId,
    const std::string& polyTableName,
    const std::string& queryStr) {
  auto itr = poly_caches_.find(gpuId);
  RUNTIME_EX_ASSERT(itr != poly_caches_.end(),
                    "Cannot find poly cached data for gpuId " + std::to_string(gpuId));

  bool found;
  PolyCacheMap::iterator poly_itr;
  SqlCache_by_sql::iterator sql_itr;
  std::tie(found, poly_itr, sql_itr) = getSqlItr(&(itr->second), polyTableName, queryStr);
  RUNTIME_EX_ASSERT(found,
                    "Cannot find poly cached data for table " + polyTableName +
                        " with sql " + queryStr);

// TODO(croot): update the last update time?
#ifdef HAVE_CUDA
  return sql_itr->sql_poly_data_table_ptr->getCudaHandlesPreQuery(gpuId);
#else
  return PolyCudaHandles();
#endif
}

PolyBufferPtrs SqlPolyQueryCacheMap::getBufferPtrsPreQuery(
    GpuId gpuId,
    const std::string& polyTableName,
    const std::string& queryStr) {
  auto itr = poly_caches_.find(gpuId);
  RUNTIME_EX_ASSERT(itr != poly_caches_.end(),
                    "Cannot find poly cached data for gpuId " + std::to_string(gpuId));

  bool found;
  PolyCacheMap::iterator poly_itr;
  SqlCache_by_sql::iterator sql_itr;
  std::tie(found, poly_itr, sql_itr) = getSqlItr(&(itr->second), polyTableName, queryStr);
  RUNTIME_EX_ASSERT(found,
                    "Cannot find poly cached data for table " + polyTableName +
                        " with sql " + queryStr);

  return sql_itr->sql_poly_data_table_ptr->getBufferPtrsPreQuery(gpuId);
}

void SqlPolyQueryCacheMap::setRowsAndPolysPerRenderGroup(
    GpuId gpuId,
    const std::string& polyTableName,
    const std::string& queryStr,
    RowsAndPolysPerRenderGroupUqPtr&& rowsAndPolysPerRenderGroup) {
  auto itr = poly_caches_.find(gpuId);
  RUNTIME_EX_ASSERT(itr != poly_caches_.end(),
                    "Cannot find poly cached data for gpuId " + std::to_string(gpuId));

  bool found;
  PolyCacheMap::iterator poly_itr;
  SqlCache_by_sql::iterator sql_itr;
  std::tie(found, poly_itr, sql_itr) = getSqlItr(&(itr->second), polyTableName, queryStr);
  RUNTIME_EX_ASSERT(found,
                    "Cannot find poly cached data for table " + polyTableName +
                        " with sql " + queryStr);

  sql_itr->sql_poly_data_table_ptr->setRowsAndPolysPerRenderGroup(
      gpuId, std::move(rowsAndPolysPerRenderGroup));
}

void SqlPolyQueryCacheMap::setFirstVertPerRow(GpuId gpuId,
                                              const std::string& polyTableName,
                                              FirstVertPerRow&& firstVertPerRowMoved) {
  // find gpu data
  auto gpu_itr = poly_caches_.find(gpuId);
  CHECK(gpu_itr != poly_caches_.end());
  auto& gpu_data = gpu_itr->second;

  // find table data
  auto range = poly_table_map_.equal_range(polyTableName);
  auto range_itr = range.first;
  for (; range_itr != range.second; ++range_itr) {
    if ((*range_itr)->per_gpu_data == &gpu_data) {
      break;
    }
  }
  CHECK(range_itr != poly_table_map_.end());
  CHECK((*range_itr)->vbo) << "only needed for legacy poly caching";

  // find poly vert cache
  PolyCache_by_ptr& cache_poly_lookup = gpu_data.poly_cache_map.get<CachePolyPtrTag>();
  auto cache_itr = cache_poly_lookup.find(*range_itr);
  decltype(cache_itr)* itr_to_use = &cache_itr;
  if (cache_itr == cache_poly_lookup.end()) {
    PolyCache_by_ptr& overflow_poly_lookup =
        gpu_data.overflow_poly_map.get<CachePolyPtrTag>();
    auto overflow_itr = overflow_poly_lookup.find(*range_itr);
    CHECK(overflow_itr != overflow_poly_lookup.end() && (*range_itr)->is_overflow);
    itr_to_use = &overflow_itr;
  }
  CHECK(itr_to_use);
  PolyVertCache* poly_cache = (*itr_to_use)->get();
  CHECK(poly_cache);

  poly_cache->setFirstVertPerRow(std::move(firstVertPerRowMoved));
}

const FirstVertPerRow& SqlPolyQueryCacheMap::getFirstVertPerRow(
    const GpuId gpuId,
    const std::string& polyTableName) const {
  // find gpu data
  auto gpu_itr = poly_caches_.find(gpuId);
  CHECK(gpu_itr != poly_caches_.end());
  auto& gpu_data = gpu_itr->second;

  // find table data
  auto range = poly_table_map_.equal_range(polyTableName);
  auto range_itr = range.first;
  for (; range_itr != range.second; ++range_itr) {
    if ((*range_itr)->per_gpu_data == &gpu_data) {
      break;
    }
  }
  CHECK(range_itr != poly_table_map_.end());
  CHECK((*range_itr)->vbo) << "Only supports legacy poly caching currently";

  // find poly vert cache
  const auto& cache_poly_lookup = gpu_data.poly_cache_map.get<CachePolyPtrTag>();
  auto cache_itr = cache_poly_lookup.find(*range_itr);
  decltype(cache_itr)* itr_to_use = &cache_itr;
  if (cache_itr == cache_poly_lookup.end()) {
    const auto& overflow_poly_lookup = gpu_data.overflow_poly_map.get<CachePolyPtrTag>();
    auto overflow_itr = overflow_poly_lookup.find(*range_itr);
    CHECK(overflow_itr != overflow_poly_lookup.end() && (*range_itr)->is_overflow);
    itr_to_use = &overflow_itr;
  }
  CHECK(itr_to_use);
  PolyVertCache* poly_cache = (*itr_to_use)->get();
  CHECK(poly_cache);

  // return data
  return poly_cache->first_vert_per_row;
}

void SqlPolyQueryCacheMap::updateCachePostQuery(
    GpuId gpuId,
    const std::string& polyTableName,
    const std::string& queryStr,
    const QueryDataLayoutShPtr& ssboLayoutPtr,
    const QueryDataLayoutShPtr& vertLayoutPtr) {
  auto itr = poly_caches_.find(gpuId);
  RUNTIME_EX_ASSERT(itr != poly_caches_.end(),
                    "Cannot find poly cached data for gpuId " + std::to_string(gpuId));

  bool found;
  PolyCacheMap::iterator poly_itr;
  SqlCache_by_sql::iterator sql_itr;
  std::tie(found, poly_itr, sql_itr) = getSqlItr(&(itr->second), polyTableName, queryStr);
  RUNTIME_EX_ASSERT(found,
                    "Cannot find poly cached data for table " + polyTableName +
                        " with sql " + queryStr);

  sql_itr->sql_poly_data_table_ptr->updatePostQuery(gpuId, vertLayoutPtr, ssboLayoutPtr);
  if (vertLayoutPtr) {
    sql_itr->sql_poly_data_table_ptr->setVboLayout(vertLayoutPtr);
  }
  if (ssboLayoutPtr) {
    sql_itr->sql_poly_data_table_ptr->setSsboLayout(ssboLayoutPtr);
  }

  auto& sql_lookup = (*poly_itr)->sql_cache_map.get<CacheSqlTag>();
  sql_lookup.modify(sql_itr, ChangeLastUsedTime());
}

SqlQueryPolyDataTableCacheShPtr SqlPolyQueryCacheMap::getPolyTableCache(
    const std::string& polyTableName,
    const std::string& queryStr) {
  bool found;
  PolyCacheMap::iterator poly_itr;
  SqlCache_by_sql::iterator sql_itr;

  // NOTE: still assumes a cache exists on a single gpu
  auto range = poly_table_map_.equal_range(polyTableName);

  for (auto range_itr = range.first; range_itr != range.second; ++range_itr) {
    if (range_itr->use_count() != 2 || !(*range_itr)->per_gpu_data) {
      continue;
    }
    std::tie(found, poly_itr, sql_itr) =
        getSqlItr((*range_itr)->per_gpu_data, polyTableName, queryStr);

    if (found) {
      return sql_itr->sql_poly_data_table_ptr;
    }
  }
  THROW_RUNTIME_EX("Cannot find poly cached data for table " + polyTableName +
                   " with sql " + queryStr);
  return nullptr;
}

void SqlPolyQueryCacheMap::notifyCacheRelease(
    const SqlQueryPolyDataTableCacheShPtr& releasedCachePtr,
    const std::string* swapQueryStr) {
  if (!releasedCachePtr) {
    return;
  }

  auto& poly_table_name = releasedCachePtr->getPolyTableNameRef();
  auto& query_str = releasedCachePtr->getSqlQueryStrRef();
  auto range = poly_table_map_.equal_range(poly_table_name);

  // using a next_itr here as a look-ahead so we always have a valid itr to look at since
  // the range_itr can be erased, and therefore invalidated
  auto next_itr = range.first;
  for (auto range_itr = next_itr++; range_itr != range.second; range_itr = next_itr++) {
    auto gpu_data = (*range_itr)->per_gpu_data;
    CHECK(gpu_data);
    auto itr = gpu_data->poly_cache_map.find(poly_table_name);
    if (itr == gpu_data->poly_cache_map.end()) {
      continue;
    }

    SqlCache_by_sql& sql_lookup = (*itr)->sql_cache_map.get<CacheSqlTag>();
    auto sql_itr = sql_lookup.find(query_str);
    if (sql_itr == sql_lookup.end()) {
      continue;
    }

    if (sql_itr->sql_poly_data_table_ptr.use_count() == 2) {
      // this means that releasedCachePtr is the last reference to the cache, so the cache
      // can be removed or swapped for another pending query. If this is the last existing
      // cache for the poly table, then we can remove the full cache for the poly table.
      size_t num_bytes;

      GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpu_data->getDeviceContext(),
                                                       true);

      auto ptr = sql_itr->sql_poly_data_table_ptr;
      CHECK(ptr);
      if (!swapQueryStr) {
        num_bytes = inactivatePolyDataTable(*gpu_data, *ptr, true, (*itr)->vbo.get());
      } else {
        num_bytes = inactivatePolyDataTable(*gpu_data, *ptr, false, (*itr)->vbo.get());
      }
      CHECK(num_bytes == sql_itr->total_used_bytes);
      sql_lookup.erase(sql_itr);

      if (sql_lookup.size() == 0 && (!swapQueryStr || !(*range_itr)->vbo)) {
        num_bytes += inactivatePolyVertCache(*gpu_data, **itr, true);
        LOG_IF(INFO, num_bytes > 0)
            << "Purging poly caches for table: " << poly_table_name << " on gpu "
            << gpu_data->getGpuId() << " clearing up " << num_bytes
            << " bytes. There are no more active sessions rendering this table.";
        poly_table_map_.erase(range_itr);
        gpu_data->poly_cache_map.erase(itr);
        CHECK(gpu_data->overflow_poly_map.find(poly_table_name) ==
              gpu_data->overflow_poly_map.end());
      } else {
        LOG_IF(INFO, num_bytes > 0)
            << "Purging poly caches for query: " << query_str << " on gpu "
            << gpu_data->getGpuId() << " clearing up " << num_bytes
            << " bytes. There are no more active sessions rendering this query.";
        CHECK(num_bytes <= (*itr)->total_used_bytes);
        (*itr)->total_used_bytes -= num_bytes;
      }

      CHECK_LE(num_bytes, gpu_data->total_cached_used_bytes);
      CHECK_LE(gpu_data->total_cached_used_bytes, gpu_data->total_used_bytes);
      gpu_data->total_cached_used_bytes -= num_bytes;
      gpu_data->total_used_bytes -= num_bytes;
    }
  }
}

void SqlPolyQueryCacheMap::notifyCacheToBeUsed(const std::string& tableName,
                                               const std::string& queryStr) {
  bool found{false};
  PolyCacheMap::iterator poly_itr;
  SqlCache_by_sql::iterator sql_itr;

  auto range = poly_table_map_.equal_range(tableName);
  RUNTIME_EX_ASSERT(range.first != poly_table_map_.end(),
                    "Cannot find poly cache data for table \"" + tableName +
                        "\". Cannot update last used time.");

  for (auto range_itr = range.first; range_itr != range.second; ++range_itr) {
    CHECK_EQ(range_itr->use_count(), 2);
    CHECK((*range_itr)->per_gpu_data);

    bool local_found{false};
    std::tie(local_found, poly_itr, sql_itr) =
        getSqlItr((*range_itr)->per_gpu_data->poly_cache_map, tableName, queryStr);
    if (!local_found) {
      std::tie(local_found, poly_itr, sql_itr) =
          getSqlItr((*range_itr)->per_gpu_data->overflow_poly_map, tableName, queryStr);
    }

    if (local_found) {
      found = true;
      auto& sql_lookup = (*poly_itr)->sql_cache_map.get<CacheSqlTag>();
      sql_lookup.modify(sql_itr, ChangeLastUsedTime());
    }
  }

  RUNTIME_EX_ASSERT(found,
                    "Cannot find poly cache data for table \"" + tableName +
                        "\" with sql \"" + queryStr +
                        "\". Cannot update last used time.");
}

bool SqlPolyQueryCacheMap::hasCache(const std::string& tableName) const {
  auto range = poly_table_map_.equal_range(tableName);
  for (auto range_itr = range.first; range_itr != range.second; ++range_itr) {
    auto gpu_data = (*range_itr)->per_gpu_data;
    if (range_itr->use_count() == 2 && gpu_data &&
        (gpu_data->poly_cache_map.find(tableName) != gpu_data->poly_cache_map.end() ||
         gpu_data->overflow_poly_map.find(tableName) !=
             gpu_data->overflow_poly_map.end())) {
      return true;
    }
  }
  return false;
}

bool SqlPolyQueryCacheMap::hasCache(const std::string& tableName,
                                    const GpuId gpuId) const {
  auto itr = poly_caches_.find(gpuId);
  if (itr == poly_caches_.end()) {
    return false;
  }

  return itr->second.poly_cache_map.find(tableName) != itr->second.poly_cache_map.end() ||
         itr->second.overflow_poly_map.find(tableName) !=
             itr->second.overflow_poly_map.end();
}

bool SqlPolyQueryCacheMap::hasCache(const std::string& tableName,
                                    const std::string& queryStr) const {
  bool found = false;
  PolyCacheMap::iterator poly_itr;
  SqlCache_by_sql::iterator sql_itr;

  auto range = poly_table_map_.equal_range(tableName);

  for (auto range_itr = range.first; range_itr != range.second && !found; ++range_itr) {
    if (range_itr->use_count() != 2 || !(*range_itr)->per_gpu_data) {
      continue;
    }

    std::tie(found, poly_itr, sql_itr) =
        getSqlItr((*range_itr)->per_gpu_data->poly_cache_map, tableName, queryStr);
    if (!found) {
      std::tie(found, poly_itr, sql_itr) =
          getSqlItr((*range_itr)->per_gpu_data->overflow_poly_map, tableName, queryStr);
    }
    return found;
  }
  return found;
}

bool SqlPolyQueryCacheMap::hasCache(const std::string& tableName,
                                    const std::string& queryStr,
                                    const GpuId gpuId) const {
  auto itr = poly_caches_.find(gpuId);
  if (itr == poly_caches_.end()) {
    return false;
  }

  bool found;
  PolyCacheMap::iterator polyitr;
  SqlCache_by_sql::iterator sqlitr;
  std::tie(found, polyitr, sqlitr) =
      getSqlItr(itr->second.poly_cache_map, tableName, queryStr);
  if (!found) {
    std::tie(found, polyitr, sqlitr) =
        getSqlItr(itr->second.overflow_poly_map, tableName, queryStr);
  }
  return found;
}

}  // namespace QueryRenderer
