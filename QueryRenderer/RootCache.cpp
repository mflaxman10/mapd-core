#include <CudaMgr/CudaMgr.h>
#include <GfxDriver/DriverInstance.h>
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/RenderError.h>
#include <GfxDriver/Settings/RendererSettings.h>
#include <GfxDriver/Settings/WindowSettings.h>
#include <GfxDriver/ShaderCompiler/Library.h>
#include <Shared/Rendering/HitTestTypes.h>

#include "QueryRenderManager.h"
#include "QueryRendererContext.h"
#include "Rendering/DistributedRenderBufferCompositor.h"
#include "Rendering/QueryFramebuffer.h"
#include "Rendering/QueryIdMapPboPool.h"
#include "Rendering/QueryRenderCompositor.h"
#include "Rendering/QueryRenderSMAAPass.h"
#include "RootCache.h"

#include <Catalog/Catalog.h>

#include <chrono>

#ifdef HAVE_CUDA
// don't reorder
#include <cuda.h>
#if CUDA_VERSION < 10010
using namespace gl;  // note, we need to do this before importing from cudaGL.h
#endif               // CUDA_VERSION < 10010
#include <cudaGL.h>
#endif  // HAVE_CUDA

namespace QueryRenderer {

namespace {
template <typename T1, typename T2>
void inactivateBuffer(QueryBufferPool<T1>& bufferPool,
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

inline size_t numBytesFromResults(const std::shared_ptr<ResultSet>& results) {
  if (!results || results->definitelyHasNoRows()) {
    return 0;
  }
  if (!results->getStorage()) {
    // valid results but with no storage
    // this only happens for in-situ polys
    // must compute estimated size some other way
    // @TODO simon.eves
    // HOW TO ESTIMATE THE SIZE WITH NO ResultRows?
    return 0;
  }
  return results->getQueryMemDesc().getBufferSizeBytes(results->getDeviceType());
}
}  // namespace

const std::chrono::milliseconds SqlPolyQueryCacheMap::maxRsrcIdleTime =
    std::chrono::milliseconds(300000);

size_t SqlPolyQueryCacheMap::_inactivatePolyDataTableCaches(
    SqlPolyQueryCacheMap::PerGpuData& gpuData,
    BaseQueryPolyDataTable::PerGpuData& cacheBuffers,
    const bool deleteRsrc,
    const QueryVertexBuffer* polyTableVbo) {
  size_t numBytes(0);
  auto& root_per_gpu_data = gpuData.getRootPerGpuData();
  if ((!polyTableVbo || polyTableVbo != cacheBuffers.vbo.get()) && cacheBuffers.vbo) {
    // Handles the case where the vbos are stored per-sql. Also had to pay attention to
    // the unlikely case where one user would use the per-table caching approach and
    // another the per-sql way. The input polyTableVbo is a pointer to the per-table
    // cached vertex buffer, if it exists. If the polyTableVbo is null or it doesn't equal
    // the per-sql vbo, then we know this particular set of cached buffers is the per-sql
    // way, so delete the vbo here.
    numBytes += cacheBuffers.vbo->getNumUsedBytes();
    inactivateBuffer(root_per_gpu_data.getVboBufferPool(), cacheBuffers.vbo, deleteRsrc);
  }
  if (cacheBuffers.ssbo) {
    numBytes += cacheBuffers.ssbo->getNumUsedBytes();
    inactivateBuffer(
        root_per_gpu_data.getSsboBufferPool(), cacheBuffers.ssbo, deleteRsrc);
  }

  if (cacheBuffers.ivbo_lines) {
    numBytes += cacheBuffers.ivbo_lines->getNumUsedBytes();
    inactivateBuffer(
        root_per_gpu_data.getIndVboBufferPool(), cacheBuffers.ivbo_lines, deleteRsrc);
  }

  if (cacheBuffers.ivbo_polys) {
    numBytes += cacheBuffers.ivbo_polys->getNumUsedBytes();
    inactivateBuffer(
        root_per_gpu_data.getIndVboBufferPool(), cacheBuffers.ivbo_polys, deleteRsrc);
  }

  if (cacheBuffers.ivbo_bounds) {
    numBytes += cacheBuffers.ivbo_bounds->getNumUsedBytes();
    inactivateBuffer(
        root_per_gpu_data.getIndVboBufferPool(), cacheBuffers.ivbo_bounds, deleteRsrc);
  }

  return numBytes;
}

size_t SqlPolyQueryCacheMap::_inactivatePolyDataTable(
    SqlPolyQueryCacheMap::PerGpuData& gpuData,
    SqlQueryPolyDataTableCache& sqlPolyDataTable,
    const bool deleteRsrc,
    const QueryVertexBuffer* polyTableVbo) {
  size_t rtn(0);
  if (!sqlPolyDataTable.isEmpty()) {
    auto& cacheBuffers = sqlPolyDataTable.getQueryBuffers(gpuData.getGpuId());
    rtn = _inactivatePolyDataTableCaches(gpuData, cacheBuffers, deleteRsrc, polyTableVbo);
  }
  sqlPolyDataTable.clear();
  return rtn;
}

size_t SqlPolyQueryCacheMap::_inactivatePolyVertCache(
    SqlPolyQueryCacheMap::PerGpuData& gpuData,
    PolyVertCache& polyVertCache,
    const bool deleteRsrc) {
  size_t numBytes = 0;
  for (auto& item : polyVertCache.sqlCacheMap) {
    auto ptr = item.sqlPolyDataTablePtr;
    CHECK(ptr);
    numBytes +=
        _inactivatePolyDataTable(gpuData, *ptr, deleteRsrc, polyVertCache.vbo.get());
  }
  polyVertCache.sqlCacheMap.clear();

  if (polyVertCache.vbo && polyVertCache.vbo.use_count() == 2) {
    numBytes += polyVertCache.vbo->getNumUsedBytes();
    inactivateBuffer(
        gpuData.getRootPerGpuData().getVboBufferPool(), polyVertCache.vbo, deleteRsrc);
  }

  return numBytes;
}

bool SqlPolyQueryCacheMap::_cleanOldCachesToMakeRoom(
    SqlPolyQueryCacheMap::PerGpuData& gpuData,
    PolyCacheMap& polyTableMap,
    const size_t maxNumBytes,
    const std::chrono::milliseconds& cutoffTime,
    const std::string* polyTableNameToKeep,
    const bool force) {
  if (!force && gpuData.totalCachedUsedBytes <= maxNumBytes) {
    return true;
  }
  auto diff = gpuData.totalCachedUsedBytes - maxNumBytes;

  size_t numBytes(0);
  std::vector<PolyCacheMap::iterator> polyCaches;
  std::unordered_map<
      SqlCache_by_lastTime*,
      std::pair<PolyVertCache*, std::vector<SqlCache_by_lastTime::iterator>>>
      sqlCaches;
  for (auto polycacheitr = gpuData.polyCacheMap.begin();
       polycacheitr != gpuData.polyCacheMap.end();
       ++polycacheitr) {
    if ((!polyTableNameToKeep ||
         *polyTableNameToKeep != (*polycacheitr)->polyTableName) &&
        (*polycacheitr)->getLastUpdateTime() < cutoffTime) {
      numBytes += (*polycacheitr)->totalUsedBytes;
      polyCaches.push_back(polycacheitr);
    } else {
      auto& sqlLookup = (*polycacheitr)->sqlCacheMap.get<CacheLastUsedTimeTag>();
      for (auto sqlcacheitr = sqlLookup.begin(); sqlcacheitr != sqlLookup.end();
           ++sqlcacheitr) {
        if (sqlcacheitr->lastUsedTime < cutoffTime) {
          numBytes += sqlcacheitr->totalUsedBytes;
          auto sqlcacheptritr = sqlCaches.find(&sqlLookup);
          if (sqlcacheptritr == sqlCaches.end()) {
            auto insertpair = sqlCaches.emplace(
                std::piecewise_construct,
                std::forward_as_tuple(&sqlLookup),
                std::forward_as_tuple(std::piecewise_construct,
                                      std::forward_as_tuple(polycacheitr->get()),
                                      std::forward_as_tuple()));
            CHECK(insertpair.second);
            sqlcacheptritr = insertpair.first;
          }
          sqlcacheptritr->second.second.push_back(sqlcacheitr);
          if (!force && numBytes >= diff) {
            break;
          }
        } else {
          break;
        }
      }
    }
    if (!force && numBytes >= diff) {
      break;
    }
  }

  if (force || numBytes >= diff) {
    if (polyCaches.size() || sqlCaches.size()) {
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpuData.getDeviceContext(),
                                                         true);
      numBytes = 0;
      for (auto& itr : polyCaches) {
        auto items = polyTableMap.equal_range((*itr)->polyTableName);
        for (auto range_itr = items.first; range_itr != items.second; ++range_itr) {
          if ((*range_itr)->perGpuDataPtr == &gpuData) {
            polyTableMap.erase(range_itr);
            break;
          }
        }
        numBytes += _inactivatePolyVertCache(gpuData, **itr, true);

        LOG_IF(INFO, numBytes > 0)
            << "Purging all poly caches on gpu " << gpuData.getGpuId()
            << " for table: " << (*itr)->polyTableName << " clearing up " << numBytes
            << " bytes. All caches have been idle for too long.";

        gpuData.polyCacheMap.erase(itr);
      }

      for (auto& itr : sqlCaches) {
        for (auto& sqlitr : itr.second.second) {
          auto ptr = sqlitr->sqlPolyDataTablePtr;
          CHECK(ptr);
          auto sqlNumBytes =
              _inactivatePolyDataTable(gpuData, *ptr, true, itr.second.first->vbo.get());
          LOG_IF(INFO, sqlNumBytes > 0)
              << "Purging poly cache: " << ptr->getSqlQueryStrRef() << " on gpu "
              << gpuData.getGpuId() << ". Clearing up " << sqlNumBytes
              << " bytes. Cache has been idle too long.";
          CHECK(sqlNumBytes <= itr.second.first->totalUsedBytes);
          itr.first->erase(sqlitr);
          itr.second.first->totalUsedBytes -= sqlNumBytes;
          numBytes += sqlNumBytes;
        }
      }
      CHECK_LE(numBytes, gpuData.totalCachedUsedBytes);
      CHECK_LE(gpuData.totalCachedUsedBytes, gpuData.totalUsedBytes);
      gpuData.totalCachedUsedBytes -= numBytes;
      gpuData.totalUsedBytes -= numBytes;
    }
    return true;
  }
  return false;
}

void SqlPolyQueryCacheMap::_clearOverflowBuffers(
    SqlPolyQueryCacheMap::PerGpuData& gpuData,
    PolyCacheMap& polyTableMap) {
  size_t numbytes = 0;
  for (auto& item : gpuData.overflowPolyMap) {
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpuData.getDeviceContext(), true);
    numbytes += _inactivatePolyVertCache(gpuData, *item, false);
    PolyCache_by_ptr& polyLookup = polyTableMap.get<CachePolyPtrTag>();
    if (polyLookup.erase(item)) {
      auto itr = gpuData.polyCacheMap.find(item->polyTableName);
      if (itr != gpuData.polyCacheMap.end()) {
        polyTableMap.insert(*itr);
      }
    }
  }
  gpuData.overflowPolyMap.clear();
  CHECK_LE(numbytes, gpuData.totalUsedBytes);
  gpuData.totalUsedBytes -= numbytes;
}

SqlPolyQueryCacheMap::SqlPolyQueryCacheMap(RootCache& prntGpuCache,
                                           const size_t maxCacheBytes)
    : prntGpuCache(prntGpuCache), _maxCacheBytes(maxCacheBytes) {
  for (auto& item : prntGpuCache.getRootPerGpuData()) {
    _polyCaches.emplace(std::piecewise_construct,
                        std::forward_as_tuple(item->getGpuId()),
                        std::forward_as_tuple(*item));
  }
}

GpuId SqlPolyQueryCacheMap::getGpuIdForPolyCache(const std::string& polyTableName,
                                                 const OptionalStr& queryStr) {
  // clear out any old unused caches
  std::chrono::milliseconds cutoffTime = getCurrentTimeMS() - maxRsrcIdleTime;
  for (auto& item : _polyCaches) {
    _cleanOldCachesToMakeRoom(item.second,
                              _polyTableMap,
                              _maxCacheBytes,
                              cutoffTime,
                              queryStr ? nullptr : &polyTableName,
                              true);
  }

  PerGpuData* gpuData = nullptr;
  auto range = _polyTableMap.equal_range(polyTableName);
  if (range.first != _polyTableMap.end()) {
    if (!queryStr) {
      for (auto range_itr = range.first; range_itr != range.second; ++range_itr) {
        if ((*range_itr)->vbo) {
          gpuData = (*range_itr)->perGpuDataPtr;
          break;
        }
      }
    } else {
      for (auto range_itr = range.first; range_itr != range.second; ++range_itr) {
        auto& sqlLookup = (*range_itr)->sqlCacheMap.get<CacheSqlTag>();
        if (sqlLookup.find(*queryStr) != sqlLookup.end()) {
          gpuData = (*range_itr)->perGpuDataPtr;
          break;
        }
      }
    }
  }
  if (!gpuData) {
    // find gpu id to use for this new cache
    // TODO(croot): query for avail mem on each gpu?
    decltype(_polyCaches)::iterator perGpuItr;
    if (_polyCaches.size() == 1) {
      perGpuItr = _polyCaches.begin();
    } else {
      perGpuItr = std::min_element(
          _polyCaches.begin(), _polyCaches.end(), [](auto& item1, auto& item2) {
            return item1.second.totalUsedBytes < item2.second.totalUsedBytes;
          });
    }
    CHECK(perGpuItr != _polyCaches.end());
    gpuData = &(perGpuItr->second);
  }
  CHECK(gpuData);
  return gpuData->getGpuId();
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
      inactivateBuffer(buffer_pool, buffer, true);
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
    inactivateBuffer(buffer_pool, buffer, true);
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
  auto gpuitr = _polyCaches.find(gpuId);
  CHECK(gpuitr != _polyCaches.end());
  auto& gpuData = gpuitr->second;
  auto& rootGpuData = gpuData.getRootPerGpuData();

  auto range = _polyTableMap.equal_range(polyTableName);
  auto vboNumBytes = std::max(initTableData.numVertBytes, 0L);
  auto uniqueNumBytes = static_cast<size_t>(std::max(initTableData.numDataBytes, 0L) +
                                            std::max(initTableData.numLineLoopBytes, 0L) +
                                            std::max(initTableData.numPolyBytes, 0L) +
                                            std::max(initTableData.numBoundsBytes, 0L) +
                                            (useLegacyCache ? 0L : vboNumBytes));
  auto totalNumBytes = static_cast<size_t>(
      uniqueNumBytes + (useLegacyCache ? std::max(initTableData.numVertBytes, 0L) : 0L));

  PolyVertCache* polyCache = nullptr;
  SqlQueryPolyDataTableCache* sqlPolyCache = nullptr;
  PolySqlCacheMap::iterator sqlitr;

  bool useCacheBuffers = true;

  auto range_itr = range.first;
  for (; range_itr != range.second; ++range_itr) {
    if ((*range_itr)->perGpuDataPtr == &gpuData) {
      break;
    }
  }
  if (range_itr == _polyTableMap.end()) {
    RUNTIME_EX_ASSERT(vertLayoutPtr,
                      "Cannot create a poly query cache for table " + polyTableName +
                          " without a vertex layout ptr");

    if (gpuData.totalCachedUsedBytes + totalNumBytes > _maxCacheBytes) {
      useCacheBuffers = false;
      LOG(INFO) << "Cannot cache " << totalNumBytes << " bytes ("
                << (useLegacyCache ? totalNumBytes - uniqueNumBytes
                                   : initTableData.numVertBytes)
                << " for vbo/ibo) for poly query: " << queryStr << " on gpu " << gpuId
                << ". There is currently " << gpuData.totalCachedUsedBytes << " of "
                << _maxCacheBytes << " total bytes used in the poly cache.";
    }

    PolyCacheMap* polyCacheMapToUse;
    if (useCacheBuffers) {
      polyCacheMapToUse = &(gpuData.polyCacheMap);
    } else {
      polyCacheMapToUse = &(gpuData.overflowPolyMap);
    }

    auto polyemplaceitr = polyCacheMapToUse->emplace(
        std::make_shared<PolyVertCache>(&gpuData, polyTableName, !useCacheBuffers));
    CHECK(polyemplaceitr.second);
    auto insertrtn = _polyTableMap.insert(*(polyemplaceitr.first));
    CHECK(insertrtn.second);
    polyCache = (*(polyemplaceitr.first)).get();
    auto sqlemplaceitr = polyCache->sqlCacheMap.emplace(
        std::make_shared<SqlQueryPolyDataTableCache>(prntGpuCache,
                                                     polyTableName,
                                                     queryStr,
                                                     resultPtr,
                                                     rowSetMemOwnerPtr,
                                                     couldRunInSitu));
    CHECK(sqlemplaceitr.second);
    sqlitr = sqlemplaceitr.first;

    LOG_IF(INFO, useCacheBuffers)
        << "Caching " << totalNumBytes << " bytes ("
        << (useLegacyCache ? totalNumBytes - uniqueNumBytes : initTableData.numVertBytes)
        << " for vbo/ibo) for poly query: " << queryStr << " on gpu " << gpuId;
  } else {
    PolyCache_by_ptr& cachePolyLookup = gpuData.polyCacheMap.get<CachePolyPtrTag>();
    PolyCache_by_ptr& overflowPolyLookup = gpuData.overflowPolyMap.get<CachePolyPtrTag>();

    auto cacheitr = cachePolyLookup.find(*range_itr);
    auto overflowitr = overflowPolyLookup.find(*range_itr);
    decltype(cacheitr)* itrtouse = &cacheitr;
    useCacheBuffers = (cacheitr != cachePolyLookup.end());
    if (!useCacheBuffers) {
      CHECK(overflowitr != overflowPolyLookup.end() && (*range_itr)->isOverflow);
      itrtouse = &overflowitr;
    }

    polyCache = (*itrtouse)->get();
    auto sqlmap = &polyCache->sqlCacheMap;

    SqlCache_by_sql* sqlLookup = &(sqlmap->get<CacheSqlTag>());
    auto sqlcacheitr = sqlLookup->find(queryStr);
    if (sqlcacheitr == sqlLookup->end()) {
      if (useCacheBuffers &&
          gpuData.totalCachedUsedBytes + uniqueNumBytes > _maxCacheBytes) {
        useCacheBuffers = false;

        if (overflowitr == overflowPolyLookup.end()) {
          auto polyemplaceitr = gpuData.overflowPolyMap.emplace(
              std::make_shared<PolyVertCache>(&gpuData, polyTableName, true));
          CHECK(polyemplaceitr.second);
          (*polyemplaceitr.first)->vbo = polyCache->vbo;
          (*polyemplaceitr.first)->ibo = polyCache->ibo;
          polyCache = polyemplaceitr.first->get();
        } else {
          polyCache = overflowitr->get();
        }
        sqlmap = &polyCache->sqlCacheMap;
        sqlLookup = &(sqlmap->get<CacheSqlTag>());
        CHECK(sqlLookup->find(queryStr) == sqlLookup->end());

        LOG(INFO) << "Cannot cache an additional " << uniqueNumBytes
                  << " bytes for query " << queryStr << " on gpu " << gpuId
                  << ". There is currently " << gpuData.totalCachedUsedBytes << " of "
                  << _maxCacheBytes
                  << " total bytes used in the poly cache. (NOTE: the entire cache for "
                     "the query requires "
                  << totalNumBytes << " bytes)";
      }

      auto sqlemplaceitr =
          sqlmap->emplace(std::make_shared<SqlQueryPolyDataTableCache>(prntGpuCache,
                                                                       polyTableName,
                                                                       queryStr,
                                                                       resultPtr,
                                                                       rowSetMemOwnerPtr,
                                                                       couldRunInSitu));
      CHECK(sqlemplaceitr.second);
      sqlitr = sqlemplaceitr.first;

      LOG_IF(INFO, useCacheBuffers)
          << "Caching " << uniqueNumBytes << " bytes for poly query: " << queryStr
          << " on gpu " << gpuId;
    } else {
      sqlLookup->modify(sqlcacheitr, ChangeLastUsedTime());
      sqlitr = sqlmap->project<CachePtrTag>(sqlcacheitr);
    }
  }

  sqlPolyCache = sqlitr->sqlPolyDataTablePtr.get();
  CHECK(polyCache && sqlPolyCache);

  auto cachedBuffers = &(sqlPolyCache->setUsedGpu(gpuData.getRootPerGpuData()));
  CHECK(cachedBuffers && (!cachedBuffers->vbo || cachedBuffers->vbo == polyCache->vbo));

  enum BufferType { VBO = 0, SSBO, IVBO_LINES, IVBO_POLYS, IVBO_BOUNDS, END };
  std::array<std::unique_ptr<AbstractBufferCache>, 5> bufferCaches = {
      std::make_unique<UpdateBufferCache<QueryResultVertexBuffer>>(  // VBO
          initTableData.numVertBytes,
          sqlPolyCache,
          useLegacyCache ? polyCache->vbo : cachedBuffers->vbo,
          rootGpuData.getVboBufferPool()),
      std::make_unique<UpdateBufferCache<QueryResultShaderStorageBuffer>>(  // SSBO
          initTableData.numDataBytes,
          sqlPolyCache,
          cachedBuffers->ssbo,
          rootGpuData.getSsboBufferPool()),
      std::make_unique<UpdateBufferCache<QueryResultIndirectVbo>>(  // IVBO_LINES
          initTableData.numLineLoopBytes,
          sqlPolyCache,
          cachedBuffers->ivbo_lines,
          rootGpuData.getIndVboBufferPool()),
      std::make_unique<UpdateBufferCache<QueryResultIndirectVbo>>(  // IVBO_POLYS
          initTableData.numPolyBytes,
          sqlPolyCache,
          cachedBuffers->ivbo_polys,
          rootGpuData.getIndVboBufferPool()),
      std::make_unique<UpdateBufferCache<QueryResultIndirectVbo>>(  // IVBO_BOUNDS
          initTableData.numBoundsBytes,
          sqlPolyCache,
          cachedBuffers->ivbo_bounds,
          rootGpuData.getIndVboBufferPool())};

  auto currUniqueNumBytes = sqlitr->totalUsedBytes;
  auto currNumBytes =
      (useLegacyCache ? bufferCaches[BufferType::VBO]->currBufferSize() : 0L) +
      currUniqueNumBytes;

  for (int i = 0; i < BufferType::END; ++i) {
    if (bufferCaches[i]->num_bytes < 0) {
      auto bytes = bufferCaches[i]->currBufferSize();
      totalNumBytes += bytes;
      uniqueNumBytes += (!useLegacyCache || i > BufferType::VBO ? bytes : 0);
    }
  }

  int64_t uniqueByteDiff =
      static_cast<int64_t>(uniqueNumBytes) - static_cast<int64_t>(currUniqueNumBytes);
  int64_t totalByteDiff =
      static_cast<int64_t>(totalNumBytes) - static_cast<int64_t>(currNumBytes);

  if (useCacheBuffers && gpuData.totalCachedUsedBytes + totalByteDiff > _maxCacheBytes) {
    // If we reach here it means that the poly table and query are found in the cache,
    // but its buffers are being resized for some reason (i.e. the verts changed or
    // something) causing a resize event, and the buffer resize exceeds the cache limit.
    THROW_RUNTIME_EX("Resizing poly buffers not supported yet");
    useCacheBuffers = false;
  }

  auto updateBufferCache = [&gpuData, &polyCache, &useCacheBuffers](
                               AbstractBufferCache& buffer_cache) {
    int64_t bytediff = 0;
    if (buffer_cache.num_bytes > 0) {
      if (!buffer_cache.hasCurrBuffer()) {
        buffer_cache.create();
        bytediff = buffer_cache.num_bytes;
      } else {
        bytediff =
            static_cast<int64_t>(buffer_cache.num_bytes) - buffer_cache.currBufferSize();
        buffer_cache.rebuild();
      }
    } else if (buffer_cache.num_bytes == 0) {
      bytediff = -buffer_cache.currBufferSize();
      buffer_cache.release();
    }
    gpuData.totalUsedBytes += bytediff;
    if (useCacheBuffers) {
      gpuData.totalCachedUsedBytes += bytediff;
      polyCache->totalUsedBytes += bytediff;
    }
    return bytediff;
  };

  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpuData.getDeviceContext(), true);

  int64_t accumByteDiff = 0;
  for (int i = 0; i < BufferType::END; ++i) {
    accumByteDiff += updateBufferCache(*bufferCaches[i]);
    if (i == BufferType::VBO) {
      if (useLegacyCache) {
        if (polyCache->vbo) {
          if (vertLayoutPtr) {
            polyCache->vbo->setQueryDataLayout(
                vertLayoutPtr, initTableData.numVertBytes, 0);
          }
          sqlPolyCache->setVboLayout(
              vertLayoutPtr ? vertLayoutPtr : polyCache->vbo->getQueryDataLayout());
        }
        if (cachedBuffers->vbo && cachedBuffers->vbo != polyCache->vbo) {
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
              << "A new vbo buffer: " << std::hex << polyCache->vbo.get()
              << " is replacing the vbo: " << cachedBuffers->vbo.get()
              << " for the poly table \"" << polyTableName
              << "\". This may not properly rebuild any VAOs referencing the vbo "
                 "that is being replaced.";
        }
        cachedBuffers->vbo = polyCache->vbo;
      } else if (vertLayoutPtr) {
        if (cachedBuffers->vbo) {
          cachedBuffers->vbo->setQueryDataLayout(
              vertLayoutPtr, initTableData.numVertBytes, 0);
        }
        sqlPolyCache->setVboLayout(vertLayoutPtr);
      }
    } else if (i == BufferType::SSBO) {
      if (ssboLayoutPtr) {
        if (cachedBuffers->ssbo) {
          cachedBuffers->ssbo->setQueryDataLayout(
              ssboLayoutPtr, initTableData.numDataBytes, 0);
        }
        sqlPolyCache->setSsboLayout(ssboLayoutPtr);
      }
    }
  }

  // NOTE: managing the counts here can be dangerous if the underlying
  // buffers are changed externally somewhere. Currently there's no where
  // in the code that does this other than here, but if it does happen
  // at some point, then this can get out of sync quick.
  CHECK_EQ(totalByteDiff, accumByteDiff);
  polyCache->sqlCacheMap.modify(sqlitr, ChangeTotalUsedBytes(uniqueByteDiff));
  if (useCacheBuffers) {
    LOG_IF(INFO, totalByteDiff)
        << "Poly cache on gpu " << gpuId << " now using " << gpuData.totalCachedUsedBytes
        << " of " << _maxCacheBytes << " bytes.";
  }
}

void SqlPolyQueryCacheMap::clearOverflowBuffers() {
  for (auto& item : _polyCaches) {
    _clearOverflowBuffers(item.second, _polyTableMap);
  }
}

void SqlPolyQueryCacheMap::deleteCache(const std::string& polyTableName,
                                       const OptionalStr& queryStr) {
  auto range = _polyTableMap.equal_range(polyTableName);
  if (range.first == _polyTableMap.end()) {
    return;
  }

  // using a next_itr here as a look-ahead so we always have a valid itr to look at
  // since the range_itr can be erased, and therefore invalidated
  auto next_itr = range.first;
  for (auto range_itr = next_itr++; range_itr != range.second; range_itr = next_itr++) {
    bool deletePolyTableCache = true;
    auto gpuPtr = (*range_itr)->perGpuDataPtr;
    CHECK(gpuPtr) << polyTableName << " " << _polyTableMap.count(polyTableName);
    size_t numBytes(0);
    if (queryStr) {
      SqlCache_by_sql& sqlLookup = (*range_itr)->sqlCacheMap.get<CacheSqlTag>();
      auto sqlitr = sqlLookup.find(*queryStr);
      if (sqlitr == sqlLookup.end()) {
        continue;
      }

      // Check to see if there's only one sql cache left for this poly table on this gpu.
      // If that's the case, we can delete the entire poly table cache for that gpu.
      if (sqlLookup.size() > 1) {
        CHECK(sqlitr->sqlPolyDataTablePtr);
        numBytes = _inactivatePolyDataTable(
            *gpuPtr, *sqlitr->sqlPolyDataTablePtr, true, (*range_itr)->vbo.get());
        LOG_IF(INFO, numBytes > 0)
            << "Purging poly caches for query: " << *queryStr << " on gpu "
            << gpuPtr->getGpuId() << ". Clearing up " << numBytes << " bytes.";
        CHECK(numBytes == sqlitr->totalUsedBytes &&
              numBytes <= (*range_itr)->totalUsedBytes);
        sqlLookup.erase(sqlitr);
        (*range_itr)->totalUsedBytes -= numBytes;

        // set flag to not delete the entire poly table cache for this gpu since there are
        // additional sql caches remaining
        deletePolyTableCache = false;
      }
    }

    if (deletePolyTableCache) {
      numBytes = _inactivatePolyVertCache(*gpuPtr, **range_itr, true);
      LOG_IF(INFO, numBytes > 0)
          << "Purging poly caches for all queryies for table: " << polyTableName
          << " on gpu " << gpuPtr->getGpuId() << ". Clearing up " << numBytes
          << " bytes.";
      _polyTableMap.erase(range_itr);
      auto gpu_range = gpuPtr->polyCacheMap.equal_range(polyTableName);
      gpuPtr->polyCacheMap.erase(gpu_range.first, gpu_range.second);
    }

    CHECK_LE(gpuPtr->totalCachedUsedBytes, gpuPtr->totalUsedBytes);
    LOG_IF(WARNING, numBytes > gpuPtr->totalCachedUsedBytes)
        << "Found out-of-sync cache state on gpu " << gpuPtr->getGpuId()
        << ". Trying to clear " << numBytes << " bytes but the cache state has "
        << gpuPtr->totalCachedUsedBytes << " of " << gpuPtr->totalUsedBytes
        << " bytes used. Re-setting used bytes to 0.";
    numBytes = std::min(numBytes, gpuPtr->totalCachedUsedBytes);
    gpuPtr->totalCachedUsedBytes -= numBytes;
    gpuPtr->totalUsedBytes -= numBytes;
  }
}

std::tuple<bool,
           SqlPolyQueryCacheMap::PolyCacheMap::iterator,
           SqlPolyQueryCacheMap::SqlCache_by_sql::iterator>
SqlPolyQueryCacheMap::_getSqlItr(const SqlPolyQueryCacheMap::PolyCacheMap& polyMap,
                                 const std::string& polyTableName,
                                 const std::string& queryStr) {
  auto polyitr = polyMap.find(polyTableName);
  if (polyitr == polyMap.end()) {
    return std::make_tuple(false, polyitr, SqlCache_by_sql::iterator());
  }

  auto& sqlLookup = (*polyitr)->sqlCacheMap.get<CacheSqlTag>();
  auto sqlitr = sqlLookup.find(queryStr);
  return std::make_tuple(sqlitr != sqlLookup.end(), polyitr, sqlitr);
}

std::tuple<bool,
           SqlPolyQueryCacheMap::PolyCacheMap::iterator,
           SqlPolyQueryCacheMap::SqlCache_by_sql::iterator>
SqlPolyQueryCacheMap::_getSqlItr(const SqlPolyQueryCacheMap::PerGpuData* gpuData,
                                 const std::string& polyTableName,
                                 const std::string& queryStr) {
  auto rtn = _getSqlItr(gpuData->polyCacheMap, polyTableName, queryStr);
  if (std::get<0>(rtn)) {
    return rtn;
  }
  return _getSqlItr(gpuData->overflowPolyMap, polyTableName, queryStr);
}

PolyTableByteData SqlPolyQueryCacheMap::getPolyBufferByteData(
    GpuId gpuId,
    const std::string& polyTableName,
    const std::string& queryStr) const {
  auto itr = _polyCaches.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _polyCaches.end(),
                    "Cannot find poly cached data for gpuId " + std::to_string(gpuId));

  bool found;
  PolyCacheMap::iterator polyitr;
  SqlCache_by_sql::iterator sqlitr;
  std::tie(found, polyitr, sqlitr) = _getSqlItr(&(itr->second), polyTableName, queryStr);
  RUNTIME_EX_ASSERT(found,
                    "Cannot find poly cached data for table " + polyTableName +
                        " with sql " + queryStr);

  return sqlitr->sqlPolyDataTablePtr->getPolyBufferByteData(gpuId);
}

PolyTableDataInfo SqlPolyQueryCacheMap::getPolyBufferData(
    GpuId gpuId,
    const std::string& polyTableName,
    const std::string& queryStr) const {
  auto itr = _polyCaches.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _polyCaches.end(),
                    "Cannot find poly cached data for gpuId " + std::to_string(gpuId));

  bool found;
  PolyCacheMap::iterator polyitr;
  SqlCache_by_sql::iterator sqlitr;
  std::tie(found, polyitr, sqlitr) = _getSqlItr(&(itr->second), polyTableName, queryStr);
  RUNTIME_EX_ASSERT(found,
                    "Cannot find poly cached data for table " + polyTableName +
                        " with sql " + queryStr);

  return sqlitr->sqlPolyDataTablePtr->getPolyBufferData(gpuId);
}

PolyTableLayoutInfo SqlPolyQueryCacheMap::getPolyBufferLayoutData(
    const std::string& polyTableName,
    const std::string& queryStr) const {
  bool found{false};
  PolyCacheMap::iterator polyitr;
  SqlCache_by_sql::iterator sqlitr;

  auto range = _polyTableMap.equal_range(polyTableName);
  for (auto range_itr = range.first; range_itr != range.second; ++range_itr) {
    std::tie(found, polyitr, sqlitr) =
        _getSqlItr((*range_itr)->perGpuDataPtr, polyTableName, queryStr);

    if (found) {
      return sqlitr->sqlPolyDataTablePtr->getPolyBufferLayoutData();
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
  auto itr = _polyCaches.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _polyCaches.end(),
                    "Cannot find poly cached data for gpuId " + std::to_string(gpuId));

  bool found;
  PolyCacheMap::iterator polyitr;
  SqlCache_by_sql::iterator sqlitr;
  std::tie(found, polyitr, sqlitr) = _getSqlItr(&(itr->second), polyTableName, queryStr);
  RUNTIME_EX_ASSERT(found,
                    "Cannot find poly cached data for table " + polyTableName +
                        " with sql " + queryStr);

// TODO(croot): update the last update time?
#ifdef HAVE_CUDA
  return sqlitr->sqlPolyDataTablePtr->getCudaHandlesPreQuery(gpuId);
#else
  return PolyCudaHandles();
#endif
}

PolyBufferPtrs SqlPolyQueryCacheMap::getBufferPtrsPreQuery(
    GpuId gpuId,
    const std::string& polyTableName,
    const std::string& queryStr) {
  auto itr = _polyCaches.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _polyCaches.end(),
                    "Cannot find poly cached data for gpuId " + std::to_string(gpuId));

  bool found;
  PolyCacheMap::iterator polyitr;
  SqlCache_by_sql::iterator sqlitr;
  std::tie(found, polyitr, sqlitr) = _getSqlItr(&(itr->second), polyTableName, queryStr);
  RUNTIME_EX_ASSERT(found,
                    "Cannot find poly cached data for table " + polyTableName +
                        " with sql " + queryStr);

  return sqlitr->sqlPolyDataTablePtr->getBufferPtrsPreQuery(gpuId);
}

void SqlPolyQueryCacheMap::setRowsAndPolysPerRenderGroup(
    GpuId gpuId,
    const std::string& polyTableName,
    const std::string& queryStr,
    RowsAndPolysPerRenderGroupUqPtr&& rowsAndPolysPerRenderGroup) {
  auto itr = _polyCaches.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _polyCaches.end(),
                    "Cannot find poly cached data for gpuId " + std::to_string(gpuId));

  bool found;
  PolyCacheMap::iterator polyitr;
  SqlCache_by_sql::iterator sqlitr;
  std::tie(found, polyitr, sqlitr) = _getSqlItr(&(itr->second), polyTableName, queryStr);
  RUNTIME_EX_ASSERT(found,
                    "Cannot find poly cached data for table " + polyTableName +
                        " with sql " + queryStr);

  sqlitr->sqlPolyDataTablePtr->setRowsAndPolysPerRenderGroup(
      gpuId, std::move(rowsAndPolysPerRenderGroup));
}

void SqlPolyQueryCacheMap::setFirstVertPerRow(GpuId gpuId,
                                              const std::string& polyTableName,
                                              FirstVertPerRow&& firstVertPerRowMoved) {
  // find gpu data
  auto gpuitr = _polyCaches.find(gpuId);
  CHECK(gpuitr != _polyCaches.end());
  auto& gpuData = gpuitr->second;

  // find table data
  auto range = _polyTableMap.equal_range(polyTableName);
  auto range_itr = range.first;
  for (; range_itr != range.second; ++range_itr) {
    if ((*range_itr)->perGpuDataPtr == &gpuData) {
      break;
    }
  }
  CHECK(range_itr != _polyTableMap.end());
  CHECK((*range_itr)->vbo) << "only needed for legacy poly caching";

  // find poly vert cache
  PolyCache_by_ptr& cachePolyLookup = gpuData.polyCacheMap.get<CachePolyPtrTag>();
  auto cacheitr = cachePolyLookup.find(*range_itr);
  decltype(cacheitr)* itrtouse = &cacheitr;
  if (cacheitr == cachePolyLookup.end()) {
    PolyCache_by_ptr& overflowPolyLookup = gpuData.overflowPolyMap.get<CachePolyPtrTag>();
    auto overflowitr = overflowPolyLookup.find(*range_itr);
    CHECK(overflowitr != overflowPolyLookup.end() && (*range_itr)->isOverflow);
    itrtouse = &overflowitr;
  }
  CHECK(itrtouse);
  PolyVertCache* polyCache = (*itrtouse)->get();
  CHECK(polyCache);

  polyCache->setFirstVertPerRow(std::move(firstVertPerRowMoved));
}

const FirstVertPerRow& SqlPolyQueryCacheMap::getFirstVertPerRow(
    const GpuId gpuId,
    const std::string& polyTableName) const {
  // find gpu data
  auto gpuitr = _polyCaches.find(gpuId);
  CHECK(gpuitr != _polyCaches.end());
  auto& gpuData = gpuitr->second;

  // find table data
  auto range = _polyTableMap.equal_range(polyTableName);
  auto range_itr = range.first;
  for (; range_itr != range.second; ++range_itr) {
    if ((*range_itr)->perGpuDataPtr == &gpuData) {
      break;
    }
  }
  CHECK(range_itr != _polyTableMap.end());
  CHECK((*range_itr)->vbo) << "Only supports legacy poly caching currently";

  // find poly vert cache
  const auto& cachePolyLookup = gpuData.polyCacheMap.get<CachePolyPtrTag>();
  auto cacheitr = cachePolyLookup.find(*range_itr);
  decltype(cacheitr)* itrtouse = &cacheitr;
  if (cacheitr == cachePolyLookup.end()) {
    const auto& overflowPolyLookup = gpuData.overflowPolyMap.get<CachePolyPtrTag>();
    auto overflowitr = overflowPolyLookup.find(*range_itr);
    CHECK(overflowitr != overflowPolyLookup.end() && (*range_itr)->isOverflow);
    itrtouse = &overflowitr;
  }
  CHECK(itrtouse);
  PolyVertCache* polyCache = (*itrtouse)->get();
  CHECK(polyCache);

  // return data
  return polyCache->firstVertPerRow;
}

void SqlPolyQueryCacheMap::updateCachePostQuery(
    GpuId gpuId,
    const std::string& polyTableName,
    const std::string& queryStr,
    const QueryDataLayoutShPtr& ssboLayoutPtr,
    const QueryDataLayoutShPtr& vertLayoutPtr) {
  auto itr = _polyCaches.find(gpuId);
  RUNTIME_EX_ASSERT(itr != _polyCaches.end(),
                    "Cannot find poly cached data for gpuId " + std::to_string(gpuId));

  bool found;
  PolyCacheMap::iterator polyitr;
  SqlCache_by_sql::iterator sqlitr;
  std::tie(found, polyitr, sqlitr) = _getSqlItr(&(itr->second), polyTableName, queryStr);
  RUNTIME_EX_ASSERT(found,
                    "Cannot find poly cached data for table " + polyTableName +
                        " with sql " + queryStr);

  sqlitr->sqlPolyDataTablePtr->updatePostQuery(gpuId, vertLayoutPtr, ssboLayoutPtr);
  if (vertLayoutPtr) {
    sqlitr->sqlPolyDataTablePtr->setVboLayout(vertLayoutPtr);
  }
  if (ssboLayoutPtr) {
    sqlitr->sqlPolyDataTablePtr->setSsboLayout(ssboLayoutPtr);
  }

  auto& sqlLookup = (*polyitr)->sqlCacheMap.get<CacheSqlTag>();
  sqlLookup.modify(sqlitr, ChangeLastUsedTime());
}

SqlQueryPolyDataTableCacheShPtr SqlPolyQueryCacheMap::getPolyTableCache(
    const std::string& polyTableName,
    const std::string& queryStr) {
  bool found;
  PolyCacheMap::iterator polyitr;
  SqlCache_by_sql::iterator sqlitr;

  // NOTE: still assumes a cache exists on a single gpu
  auto range = _polyTableMap.equal_range(polyTableName);

  for (auto range_itr = range.first; range_itr != range.second; ++range_itr) {
    if (range_itr->use_count() != 2 || !(*range_itr)->perGpuDataPtr) {
      continue;
    }
    std::tie(found, polyitr, sqlitr) =
        _getSqlItr((*range_itr)->perGpuDataPtr, polyTableName, queryStr);

    if (found) {
      return sqlitr->sqlPolyDataTablePtr;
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

  auto& polyTableName = releasedCachePtr->getPolyTableNameRef();
  auto& queryStr = releasedCachePtr->getSqlQueryStrRef();
  auto range = _polyTableMap.equal_range(polyTableName);

  // using a next_itr here as a look-ahead so we always have a valid itr to look at since
  // the range_itr can be erased, and therefore invalidated
  auto next_itr = range.first;
  for (auto range_itr = next_itr++; range_itr != range.second; range_itr = next_itr++) {
    auto gpuPtr = (*range_itr)->perGpuDataPtr;
    CHECK(gpuPtr);
    auto itr = gpuPtr->polyCacheMap.find(polyTableName);
    if (itr == gpuPtr->polyCacheMap.end()) {
      continue;
    }

    SqlCache_by_sql& sqlLookup = (*itr)->sqlCacheMap.get<CacheSqlTag>();
    auto sqlitr = sqlLookup.find(queryStr);
    if (sqlitr == sqlLookup.end()) {
      continue;
    }

    if (sqlitr->sqlPolyDataTablePtr.use_count() == 2) {
      // this means that releasedCachePtr is the last reference to the cache, so the cache
      // can be removed or swapped for another pending query. If this is the last existing
      // cache for the poly table, then we can remove the full cache for the poly table.
      size_t numBytes;

      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpuPtr->getDeviceContext(),
                                                         true);

      auto ptr = sqlitr->sqlPolyDataTablePtr;
      CHECK(ptr);
      if (!swapQueryStr) {
        numBytes = _inactivatePolyDataTable(*gpuPtr, *ptr, true, (*itr)->vbo.get());
      } else {
        numBytes = _inactivatePolyDataTable(*gpuPtr, *ptr, false, (*itr)->vbo.get());
      }
      CHECK(numBytes == sqlitr->totalUsedBytes);
      sqlLookup.erase(sqlitr);

      if (sqlLookup.size() == 0 && (!swapQueryStr || !(*range_itr)->vbo)) {
        numBytes += _inactivatePolyVertCache(*gpuPtr, **itr, true);
        LOG_IF(INFO, numBytes > 0)
            << "Purging poly caches for table: " << polyTableName << " on gpu "
            << gpuPtr->getGpuId() << " clearing up " << numBytes
            << " bytes. There are no more active sessions rendering this table.";
        _polyTableMap.erase(range_itr);
        gpuPtr->polyCacheMap.erase(itr);
        CHECK(gpuPtr->overflowPolyMap.find(polyTableName) ==
              gpuPtr->overflowPolyMap.end());
      } else {
        LOG_IF(INFO, numBytes > 0)
            << "Purging poly caches for query: " << queryStr << " on gpu "
            << gpuPtr->getGpuId() << " clearing up " << numBytes
            << " bytes. There are no more active sessions rendering this query.";
        CHECK(numBytes <= (*itr)->totalUsedBytes);
        (*itr)->totalUsedBytes -= numBytes;
      }

      CHECK_LE(numBytes, gpuPtr->totalCachedUsedBytes);
      CHECK_LE(gpuPtr->totalCachedUsedBytes, gpuPtr->totalUsedBytes);
      gpuPtr->totalCachedUsedBytes -= numBytes;
      gpuPtr->totalUsedBytes -= numBytes;
    }
  }
}

void SqlPolyQueryCacheMap::notifyCacheToBeUsed(const std::string& tableName,
                                               const std::string& queryStr) {
  bool found{false};
  PolyCacheMap::iterator polyitr;
  SqlCache_by_sql::iterator sqlitr;

  auto range = _polyTableMap.equal_range(tableName);
  RUNTIME_EX_ASSERT(range.first != _polyTableMap.end(),
                    "Cannot find poly cache data for table \"" + tableName +
                        "\". Cannot update last used time.");

  for (auto range_itr = range.first; range_itr != range.second; ++range_itr) {
    CHECK_EQ(range_itr->use_count(), 2);
    CHECK((*range_itr)->perGpuDataPtr);

    bool local_found{false};
    std::tie(local_found, polyitr, sqlitr) =
        _getSqlItr((*range_itr)->perGpuDataPtr->polyCacheMap, tableName, queryStr);
    if (!local_found) {
      std::tie(local_found, polyitr, sqlitr) =
          _getSqlItr((*range_itr)->perGpuDataPtr->overflowPolyMap, tableName, queryStr);
    }

    if (local_found) {
      found = true;
      auto& sqlLookup = (*polyitr)->sqlCacheMap.get<CacheSqlTag>();
      sqlLookup.modify(sqlitr, ChangeLastUsedTime());
    }
  }

  RUNTIME_EX_ASSERT(found,
                    "Cannot find poly cache data for table \"" + tableName +
                        "\" with sql \"" + queryStr +
                        "\". Cannot update last used time.");
}

bool SqlPolyQueryCacheMap::hasCache(const std::string& tableName) const {
  auto range = _polyTableMap.equal_range(tableName);
  for (auto range_itr = range.first; range_itr != range.second; ++range_itr) {
    auto perGpuDataPtr = (*range_itr)->perGpuDataPtr;
    if (range_itr->use_count() == 2 && perGpuDataPtr &&
        (perGpuDataPtr->polyCacheMap.find(tableName) !=
             perGpuDataPtr->polyCacheMap.end() ||
         perGpuDataPtr->overflowPolyMap.find(tableName) !=
             perGpuDataPtr->overflowPolyMap.end())) {
      return true;
    }
  }
  return false;
}

bool SqlPolyQueryCacheMap::hasCache(const std::string& tableName,
                                    const GpuId gpuId) const {
  auto itr = _polyCaches.find(gpuId);
  if (itr == _polyCaches.end()) {
    return false;
  }

  return itr->second.polyCacheMap.find(tableName) != itr->second.polyCacheMap.end() ||
         itr->second.overflowPolyMap.find(tableName) != itr->second.overflowPolyMap.end();
}

bool SqlPolyQueryCacheMap::hasCache(const std::string& tableName,
                                    const std::string& queryStr) const {
  bool found = false;
  PolyCacheMap::iterator polyitr;
  SqlCache_by_sql::iterator sqlitr;

  auto range = _polyTableMap.equal_range(tableName);

  for (auto range_itr = range.first; range_itr != range.second && !found; ++range_itr) {
    if (range_itr->use_count() != 2 || !(*range_itr)->perGpuDataPtr) {
      continue;
    }

    std::tie(found, polyitr, sqlitr) =
        _getSqlItr((*range_itr)->perGpuDataPtr->polyCacheMap, tableName, queryStr);
    if (!found) {
      std::tie(found, polyitr, sqlitr) =
          _getSqlItr((*range_itr)->perGpuDataPtr->overflowPolyMap, tableName, queryStr);
    }
    return found;
  }
  return found;
}

bool SqlPolyQueryCacheMap::hasCache(const std::string& tableName,
                                    const std::string& queryStr,
                                    const GpuId gpuId) const {
  auto itr = _polyCaches.find(gpuId);
  if (itr == _polyCaches.end()) {
    return false;
  }

  bool found;
  PolyCacheMap::iterator polyitr;
  SqlCache_by_sql::iterator sqlitr;
  std::tie(found, polyitr, sqlitr) =
      _getSqlItr(itr->second.polyCacheMap, tableName, queryStr);
  if (!found) {
    std::tie(found, polyitr, sqlitr) =
        _getSqlItr(itr->second.overflowPolyMap, tableName, queryStr);
  }
  return found;
}

const std::chrono::milliseconds QueryResultCache::maxCacheIdleTime =
    std::chrono::milliseconds(300000);  // 5 minutes, in ms
const TableId QueryResultCache::emptyTableId = -1;

namespace {
inline uint32_t numBits(const uint64_t number) {
  return static_cast<uint64_t>(std::log2(number)) + 1;
}

constexpr bool traverseAggFunctions = false;
}  // namespace

RowIdHitTestOffsetData::RowIdHitTestOffsetData(
    const std::string& in_sql_str,
    const PhysicalTableInfoContainer& used_tables,
    const TargetEntries& result_targets)
    : sql_str(in_sql_str) {
  // Builds up the rowid bit-shift offsets from all the rowid columns in the sql.
  const auto& idLookup = used_tables.get<SelectedTableInfo::IdTag>();

  // rowid_regex captures "rowid", "rowid0", "rowid1" right now, as our shaders only
  // handle 3 separate rowids.
  auto rowid_regex = HitTestTypes::get_rowid_regex();
  std::smatch rowid_match;
  uint32_t total_bits = 0;

  // rowid_cols, rowid_tables, & rowid_offsets are const, so grab an un-const version of
  // those members and clear them out. These will be initialized/modified only in the
  // constructor
  auto& columns = const_cast<std::vector<const Analyzer::TargetEntry*>&>(rowid_cols);
  auto& tables = const_cast<std::vector<const SelectedTableInfo*>&>(rowid_tables);
  auto& offsets = const_cast<std::vector<uint32_t>&>(rowid_offsets);
  columns.clear();
  tables.clear();
  offsets.clear();

  for (auto& target : result_targets) {
    if (std::regex_match(target->get_resname(), rowid_match, rowid_regex)) {
      // found a column from the sql that matches our rowid regex, so grab the expr and
      // collect the ColumnVar to build out the table and bit-shift data
      auto expr = target->get_expr();
      CHECK(expr) << "No expr for target: " << target->toString();

      // Collect all the ColumnVar nodes from this expr, but don't collect from agg
      // functions
      std::set<const Analyzer::ColumnVar*,
               bool (*)(const Analyzer::ColumnVar*, const Analyzer::ColumnVar*)>
          colvar_set(Analyzer::ColumnVar::colvar_comp);
      expr->collect_column_var(colvar_set, traverseAggFunctions);

      if (colvar_set.size()) {
        // rowid columns should only back-reference a single table
        RUNTIME_EX_ASSERT(colvar_set.size() == 1,
                          "Invalid rowid column \"" + target->get_resname() +
                              "\" in query \"" + sql_str +
                              "\". It should reference exactly 1 rowid column from a "
                              "table, but it references " +
                              std::to_string(colvar_set.size()) + " columns.");

        auto col_target = *colvar_set.begin();
        if (col_target->get_table_id() < 0) {
          // apparently ColumnVar Expr objects can have negative table ids. I'm not sure
          // exactly the use case, but it can happen in at least 1 place -
          // i.e. RelAlgTranslator::translateInput(). The only noticeable time I've hit
          // this case is with an aggregate query such as this: "SELECT
          // zipcodes_2017.rowid, CASE WHEN rowid IN (25101) THEN LAST_SAMPLE(ZCTA5CE10)
          // END as color FROM zipcodes_2017 GROUP BY zipcodes_2017.rowid" which is a
          // legacy poly render query. If this is the only time we will see negative table
          // ids, then this should be safe as the aggregate is ultimately a non-in-situ
          // query which means we'll extract the rowid directly from the results anyway,
          // but just noting here.
          // TODO(croot): if we ever get around to gpu-reductions, meaning aggregate
          // queries in theory could be run in-situ, then what?
          continue;
        }

        // Double check that we have the table info for this rowid in the query.
        auto itr = idLookup.find(col_target->get_table_id());
        if (itr == idLookup.end()) {
          CHECK(false) << "Cannot find table id " << col_target->get_table_id()
                       << " in used tables of size " << idLookup.size()
                       << ". Query: " << sql_str;
        }

        columns.push_back(target.get());
        tables.push_back(&(*itr));

        // caculate the number of bits required to handle rowid for this table.
        const auto num_bits_for_rows = numBits(itr->num_rows);
        offsets.push_back(num_bits_for_rows);  // build out the bit-shift offsets
        total_bits += num_bits_for_rows;
      }
    }
  }

  // Validate that the number of bits required for all rowids fit within 64 bits.

  // TODO(croot): should this just be a warning instead and carry on with hit-testing
  // ignored?
  RUNTIME_EX_ASSERT(
      total_bits <= 64,
      "Cannot build a hit-testing packing policy in less than 64 bits for query \"" +
          sql_str + "\". Total number of bits required: " + std::to_string(total_bits) +
          ".");
}

/**
 * Unpacks a rowid from the id buffers from the render and returns the rowids and their
 * respective table data.
 */
HitTestTableContainer RowIdHitTestOffsetData::unpackRowId(
    const int64_t rowid_to_unpack,
    const PhysicalTableInfoContainer& used_tables) const {
  auto rowid = rowid_to_unpack;
  HitTestTableContainer hittest_table_info;

  if (rowid_offsets.size()) {
    // unpack rowids from their bit-shift offsets.
    for (size_t i = 0; i < rowid_offsets.size(); ++i) {
      auto curr_rowid = rowid & (static_cast<int64_t>(std::exp2(rowid_offsets[i])) - 1);
      if (curr_rowid > 0) {
        hittest_table_info.push_back(
            {*rowid_tables[i], {{DataTable::defaultIdColumnName, curr_rowid}}});
      }
      rowid = rowid >> rowid_offsets[i];
    }
  } else {
    // this means we could not properly backtrace the TargetValue expr to a valid table
    // (see comments in RowIdHitTestOffsetData::initialize() for more info). In this case
    // we assume the primary table from the query is the table the rowid is being from.
    auto& first_table = *used_tables.begin();
    hittest_table_info.push_back(
        {first_table, {{DataTable::defaultIdColumnName, rowid_to_unpack}}});
  }
  return hittest_table_info;
}

QueryResultCache::UpdateCacheResults::UpdateCacheResults(
    const std::shared_ptr<ResultSet>& results,
    TargetEntries&& resultTargets,
    const size_t numBytes,
    bool updateTime)
    : new_results(results)
    , new_result_targets(std::move(resultTargets))
    , new_size(numBytes)
    , update_time(updateTime) {
  new_time = getCurrentTimeMS();
}

void QueryResultCache::UpdateCacheResults::operator()(
    QueryResultCacheItemShPtr& renderCache) {
  if (update_time) {
    renderCache->lastUsedTime = new_time;
  }
  renderCache->results = std::move(new_results);
  renderCache->resultTargets = std::move(new_result_targets);
  renderCache->cachedBytes = new_size;
  CHECK(renderCache->usedTablesInQuery);
  // the new result targets above require an update of the rowid offsets to ensure
  // pointers are in-sync

  if (renderCache->hasResults()) {
    CHECK(renderCache->usedTablesInQuery);
    renderCache->rowidOffsetData = std::make_unique<RowIdHitTestOffsetData>(
        renderCache->sqlStr,
        renderCache->usedTablesInQuery->phys_tables,
        renderCache->resultTargets);
  } else {
    renderCache->rowidOffsetData = nullptr;
  }
}

void QueryResultCache::UpdateCacheGeoReturnType::operator()(
    QueryResultCacheItemShPtr& renderCache) {
  if (renderCache->results &&
      renderCache->results->getGeoReturnType() != geo_return_type_) {
    renderCache->results->setGeoReturnType(geo_return_type_);
  }
}

TableId QueryResultCache::_getNextUnusedTableId() {
  auto startId = emptyTableId - 1;  // start at id -2
  auto itr = _queryResultMap.rbegin();
  while (itr != _queryResultMap.rend() && startId == (*itr)->tableId) {
    startId = (*itr)->tableId - 1;
    itr++;
  }
  return startId;
}

void QueryResultCache::_purgeUnusedCaches() {
  size_t cnt = 0;
  size_t removedBytes = 0;
  auto itr = _queryResultMap.begin();
  for (; itr != _queryResultMap.end();) {
    if (itr->use_count() == 1) {
      // no one else is referencing the cache, so it can be removed
      cnt++;
      VLOG(1) << "QueryResultCache: purging results for query \"" << (*itr)->sqlStr
              << "\". Cache id: " << (*itr)->tableId << ". Freeing up "
              << (*itr)->cachedBytes
              << " bytes. Remaining use_count: " << (*itr)->results.use_count();
      removedBytes += (*itr)->cachedBytes;
      itr = _queryResultMap.erase(itr);
    } else {
      itr++;
    }
  }

  _totalCachedBytes -= removedBytes;
}

QueryResultCacheItemShPtr QueryResultCache::addQueryResultToCache(
    const std::string& sqlStr,
    const std::shared_ptr<ResultSet>& results,
    TargetEntries&& resultTargets,
    const std::shared_ptr<SQLSelectedTableContainer>& usedTablesInQuery,
    const bool couldRunInSitu) {
  // TODO(croot): make thread safe?

  _purgeUnusedCaches();

  auto numBytes = numBytesFromResults(results);
  auto& cacheMapBySql = _queryResultMap.get<SqlStrTag>();
  auto itr = cacheMapBySql.find(sqlStr);
  RUNTIME_EX_ASSERT(itr == cacheMapBySql.end(),
                    "The sql \"" + sqlStr +
                        "\" already exists in the cache. If there are new results, call "
                        "updateQueryResultsInCache()");

  auto tableId = _getNextUnusedTableId();
  CHECK(_queryResultMap.find(tableId) == _queryResultMap.end());

  auto rtnpair = _queryResultMap.emplace(
      std::make_shared<QueryResultCacheItem>(tableId,
                                             sqlStr,
                                             numBytes,
                                             results,
                                             std::move(resultTargets),
                                             usedTablesInQuery,
                                             couldRunInSitu));

  CHECK(rtnpair.second);
  _totalCachedBytes += numBytes;

  VLOG(1) << "Caching query \"" << sqlStr
          << "\" for hit testing with id: " << (*rtnpair.first)->tableId
          << ". Num bytes in cache: " << numBytes
          << ". Total used bytes in cache: " << _totalCachedBytes;

  return *(rtnpair.first);
}

QueryResultCacheItemShPtr QueryResultCache::updateQueryResultsInCache(
    const std::string& sqlStr,
    const std::shared_ptr<ResultSet>& results,
    TargetEntries&& resultTargets) {
  // TODO(croot): make thread safe?
  _purgeUnusedCaches();
  auto& cacheMapBySql = _queryResultMap.get<SqlStrTag>();
  auto itr = cacheMapBySql.find(sqlStr);

  RUNTIME_EX_ASSERT(
      itr != cacheMapBySql.end(),
      "A render query result cache for sql \"" + sqlStr + "\" does not exist.");

  auto numBytes = numBytesFromResults(results);
  auto currBytes = (*itr)->cachedBytes;

  cacheMapBySql.modify(itr,
                       UpdateCacheResults(results, std::move(resultTargets), numBytes));
  _totalCachedBytes += (numBytes - currBytes);
  return *itr;
}

void QueryResultCache::removeQueryResultsFromCache(
    const QueryResultCacheItemShPtr& cache_ptr) {
  // TODO(croot): make thread safe?
  CHECK(cache_ptr);
  _purgeUnusedCaches();
  auto& cacheMapByPtr = _queryResultMap.get<QueryResultItemPtrTag>();
  auto itr = cacheMapByPtr.find(cache_ptr);

  RUNTIME_EX_ASSERT(itr != cacheMapByPtr.end(),
                    "A render query result cache for sql \"" + cache_ptr->sqlStr +
                        "\" does not exist.");

  const auto bytes = (*itr)->cachedBytes;
  if (itr->use_count() <= 2) {
    VLOG(1) << "QueryResultCache: removing results for query \"" << (*itr)->sqlStr
            << "\". Cache id: " << (*itr)->tableId << ". Freeing up "
            << (*itr)->cachedBytes
            << " bytes. Remaining use_count: " << (*itr)->results.use_count();
    cacheMapByPtr.erase(itr);
    _totalCachedBytes -= bytes;
  } else {
    VLOG(1) << "Did not remove results for query \"" << cache_ptr->sqlStr
            << "\" from hit-test cache as it's being referenced by others. Remaining use "
               "count: "
            << (itr->use_count() - 1)
            << " results use count: " << (*itr)->results.use_count()
            << ", cache id: " << (*itr)->tableId << ", cached bytes: " << bytes << ".";
  }
}

void QueryResultCache::clear() {
  _queryResultMap.clear();
  _totalCachedBytes = 0;
}

bool QueryResultCache::hasQueryCache(const std::string& sqlStr) {
  _purgeUnusedCaches();
  auto& cacheMapBySql = _queryResultMap.get<SqlStrTag>();
  return cacheMapBySql.find(sqlStr) != cacheMapBySql.end();
}

HitTestCacheResults QueryResultCache::getQueryCacheResults(
    const Catalog_Namespace::Catalog& cat,
    const TableId table_id,
    const int64_t rowid_to_unpack,
    const ResultSet::GeoReturnType geo_return_type) const {
  auto itr = _queryResultMap.find(table_id);
  RUNTIME_EX_ASSERT(itr != _queryResultMap.end(),
                    "A render query result cache for table id " +
                        std::to_string(table_id) + " does not exist.");
  _queryResultMap.modify(itr, UpdateCacheGeoReturnType(geo_return_type));

  const auto& rowid_offset_data = (*itr)->rowidOffsetData;

  CHECK((*itr)->usedTablesInQuery);
  auto& used_tables = *(*itr)->usedTablesInQuery;

  HitTestTableContainer hittest_table_info;
  if (rowid_offset_data) {
    hittest_table_info =
        rowid_offset_data->unpackRowId(rowid_to_unpack, used_tables.phys_tables);
  } else {
    if ((*itr)->isProjectionQuery()) {
      // If a query is cached as a non-projection query, but it could run in-situ (i.e.
      // forced non-insitu for some reason, usually this means legacy poly rendering using
      // chunkitr interface), we can still utilize multiple rowids for backwards lookups,
      // so make sure to include all the table info for this rowid. NOTE: rowid here is
      // the index into a result set, and that result set could have multiple rowids
      std::transform(used_tables.phys_tables.begin(),
                     used_tables.phys_tables.end(),
                     std::back_inserter(hittest_table_info),
                     [rowid_to_unpack](const auto& used_table) {
                       return HitTestTableInfo{
                           used_table,
                           {{DataTable::defaultIdColumnName, rowid_to_unpack}}};
                     });
    } else {
      hittest_table_info.push_back({*used_tables.phys_tables.begin(),
                                    {{DataTable::defaultIdColumnName, rowid_to_unpack}}});
    }
  }

  // Add all view tables to the hit-test cache results if any tables the view references
  // currently exist in the hit-test results
  for (auto& view : used_tables.views) {
    HitTestTableInfo view_info{view, {}};
    auto& hittest_table_by_name = hittest_table_info.get<HitTestTableInfo::NameTag>();
    const auto& sel_tables = view.target_table_names;

    for (const auto& table : sel_tables) {
      auto itr = hittest_table_by_name.find(table);
      if (itr != hittest_table_by_name.end()) {
        CHECK_EQ(itr->col_rowid_map.size(), 1u);
        auto rowid_item = itr->col_rowid_map.begin();
        const auto& rowid_col_name = rowid_item->first;
        auto cd = cat.getMetadataForColumn(itr->getTableId(), rowid_col_name);
        CHECK(cd) << itr->getTableNameRef() << ":" << rowid_col_name;

        // gets the column name from the view if it directly aliases the table/column for
        // a rowid column
        auto column_name = view.getAliasedColumn(itr->getTableId(), cd->columnId);
        if (column_name) {
          view_info.col_rowid_map[*column_name] = rowid_item->second;
        }
      }
    }

    if (view_info.col_rowid_map.size()) {
      hittest_table_info.push_back(view_info);
    }
  }

  return {(*itr)->sqlStr,
          (*itr)->results.get(),
          (*itr)->resultTargets,
          hittest_table_info,
          (*itr)->isProjectionQuery()};
}

namespace {
inline size_t getDefaultWidth() {
  return 1;
}
inline size_t getDefaultHeight() {
  return 1;
}
}  // namespace

RootCache::RootCache(const QueryRenderManager& qrm,
                     const int32_t numGpus,
                     const int32_t startGpu,
                     const size_t renderMemBytes,
                     const size_t renderPolyCacheBytes,
                     const size_t numSamples)
    : render_mgr_(qrm)
    , numGpus(numGpus)
    , startGpu(startGpu)
    , renderMemBytes(renderMemBytes)
    , renderPolyCacheBytes(renderPolyCacheBytes)
    , numSamples(numSamples)
    , renderQueryCacheMap() {}

RootCache::~RootCache() {
  // clear out the compositors first
  if (compositorPtr) {
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&compositorPtr->getDeviceContext(),
                                                       false);
    compositorPtr = nullptr;
  }

  if (distCompPtr) {
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&distCompPtr->getDeviceContext(),
                                                       false);
    distCompPtr = nullptr;
  }
}

void RootCache::init(GfxDriver::DriverInstance& gfxDriver) {
  if (_isInitialized()) {
    return;
  }

  using WindowSettings = ::GfxDriver::Settings::WindowSettings;
  using RendererSettings = ::GfxDriver::Settings::RendererSettings;
  using IntSetting = ::GfxDriver::Settings::IntSetting;
  using StrSetting = ::GfxDriver::Settings::StrSetting;
  using IntConstant = ::GfxDriver::Settings::IntConstant;

  auto cudaMgr = render_mgr_.getCudaMgr();

#ifdef HAVE_CUDA
  CHECK(cudaMgr);
  uint32_t cudaDeviceCount;
  std::vector<CUdevice> cudaDevices(::GfxDriver::maxRenderDevices);
#endif

  int32_t maxNumGpus = static_cast<int32_t>(gfxDriver.getNumGpus());

  // TODO(scb): explicit pairing between cuda and rendering using a list of devices
  // to allow non-contiguous device selection
  if (numGpus <= 0) {
    const_cast<int32_t&>(numGpus) = maxNumGpus - startGpu;
    const_cast<int32_t&>(startGpu) =
        0;  // if using all available gpus, we must start on gpu 0
  } else {
    RUNTIME_EX_ASSERT(startGpu < maxNumGpus,
                      "QueryRenderManager initialization - Invalid start GPU: " +
                          std::to_string(startGpu) + ". There is only " +
                          std::to_string(maxNumGpus) + " GPU" +
                          (maxNumGpus > 1 ? "s" : "") + " available.");
    RUNTIME_EX_ASSERT(numGpus <= maxNumGpus,
                      "QueryRenderManager initialization is requesting the use of " +
                          std::to_string(numGpus) + "GPU" + (maxNumGpus > 1 ? "s" : "") +
                          " but only " + std::to_string(maxNumGpus) +
                          " are available for rendering.");
  }

  if (cudaMgr) {
    RUNTIME_EX_ASSERT(
        numGpus <= static_cast<int32_t>(cudaMgr->getAllDeviceProperties().size()),
        "There's a synchronization issue between CUDA/GL devices. CudaMgr num devices: " +
            std::to_string(cudaMgr->getAllDeviceProperties().size()) +
            ", num GL devices: " + std::to_string(numGpus));
  }

  const auto defaultWidth = getDefaultWidth();
  const auto defaultHeight = getDefaultHeight();

  // setup the window settings
  WindowSettings windowSettings;
  windowSettings.setViewport(0, 0, defaultWidth, defaultHeight);

  // use a pbuffer as the draw type. This will essentiall create an offline window
  // that isn't dependent on a window server.
  windowSettings.setIntSetting(IntSetting::DRAWABLE_TYPE, IntConstant::PBUFFER);
  std::string windowName = "QueryRenderer on GPU ";

  // create renderer settings that will be compatible with the window's settings.
  RendererSettings rendererSettings(windowSettings);

  uint32_t endDevice = startGpu + numGpus;
  uint32_t startDevice = startGpu;

  for (uint32_t i = startDevice; i < endDevice; ++i) {
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(nullptr, true);

    windowSettings.setStrSetting(StrSetting::NAME, windowName + std::to_string(i));
    rendererSettings.setIntSetting(IntSetting::GPU_ID, i);

    auto itr = perGpuData.insert(std::make_unique<RootPerGpuData>(
        gfxDriver.createDeviceContext(
            windowSettings, rendererSettings, render_mgr_.getShaderManager()),
        render_mgr_.getShaderManager()));

    auto& deviceContextPtr = itr.first->get()->getDeviceContext();
    ctx_guard.activate(&deviceContextPtr);

#if defined(HAVE_CUDA) && defined(MAPDGL)
    cuGLGetDevices(&cudaDeviceCount,
                   &cudaDevices[0],
                   ::GfxDriver::maxRenderDevices,
                   CU_GL_DEVICE_LIST_ALL);
    CHECK(cudaDeviceCount == 1) << "Expected 1 compatible cuda device for gl context "
                                << i << " but got " << cudaDeviceCount;
    RUNTIME_EX_ASSERT(
        cudaDevices[0] == cudaMgr->getAllDeviceProperties()[i - startDevice].device,
        "There's a synchronization issue between CUDA/OpenGL devices");
#endif
  }

  // TODO(scb): This can be folded into this function body now, but I'm keeping it
  // separate pending a proper cleanup pass on QRM and RootCache
  _initCachesAndResources();
}

void RootCache::_initCachesAndResources() {
  auto cudaMgr = render_mgr_.getCudaMgr();
  uint32_t endDevice = startGpu + numGpus;
  uint32_t startDevice = startGpu;
  RootPerGpuData* gpuDataPtr;

  const auto defaultWidth = getDefaultWidth();
  const auto defaultHeight = getDefaultHeight();

  // deactivate renderer after initialization
  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(nullptr, true);

  // now build the global gpu resources. This is done after all contexts have been built
  // so we know what extensions are supported on all.
  for (auto i = startDevice; i < endDevice; ++i) {
    if (cudaMgr) {
      // need to set a cuda context before creating gl/cuda interop buffers
      cudaMgr->setContext(i - startDevice);
    }

    auto itr = perGpuData.find(i);
    CHECK(itr != perGpuData.end());
    gpuDataPtr = itr->get();

    CHECK(gpuDataPtr->deviceContextPtr != nullptr);

    const auto& deviceContext = gpuDataPtr->getDeviceContext();
    auto& rsrcMgr = gpuDataPtr->getResourceManager();
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(&deviceContext, true);

    if (i == startDevice && numGpus > 1) {
      compositorPtr = std::make_unique<QueryRenderCompositor>(
          *this,
          cudaMgr,
          deviceContext,
          defaultWidth,
          defaultHeight,
          numSamples,
          true,
          // TODO(croot): do depth testing/stenciling in the compositor.
          false,
          false);
    }

    // TODO(croot): can make the query result buffer a unique ptr when the embedded data
    // is decoupled from the BaseQueryDataTableVBO class in QueryDataLayout.cpp and the
    // PerGpuData.vbo in that class is made into a pointer or reference.
    gpuDataPtr->queryResultBufferPtr =
        (renderMemBytes
             ? std::make_shared<QueryResultVertexBuffer>(rsrcMgr, renderMemBytes)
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
    gpuDataPtr->aaFramebufferPtr = std::make_unique<QueryFramebuffer>(
        deviceContext, defaultWidth, defaultHeight, true, false, false, 1);

    gpuDataPtr->smaaPassPtr = std::make_unique<QueryRenderSMAAPass>(
        deviceContext,
        render_mgr_.getShaderManager(),
        defaultWidth,
        defaultHeight,
        numSamples,
        QueryRenderSMAAPass::SMAAQualityPreset::kHigh,
        QueryRenderSMAAPass::SMAAEdgeDetectionType::kLuma);

    if (compositorPtr) {
      const bool overrideCompositorDepth = true;
      const bool overrideCompositorStencil = true;
      gpuDataPtr->msFramebufferPtr =
          std::make_unique<QueryFramebuffer>(compositorPtr.get(),
                                             deviceContext,
                                             &overrideCompositorDepth,
                                             &overrideCompositorStencil);
    } else {
      gpuDataPtr->msFramebufferPtr = std::make_unique<QueryFramebuffer>(
          deviceContext, defaultWidth, defaultHeight, true, true, true, numSamples);
    }

    gpuDataPtr->pboPoolUIntPtr =
        std::make_unique<QueryIdMapPboPool<unsigned int>>(rsrcMgr);
    gpuDataPtr->pboPoolIntPtr = std::make_unique<QueryIdMapPboPool<int>>(rsrcMgr);

    gpuDataPtr->vboBufferPoolPtr =
        std::make_unique<QueryBufferPool<QueryResultVertexBuffer>>(rsrcMgr);
    gpuDataPtr->iboBufferPoolPtr =
        std::make_unique<QueryBufferPool<QueryResultIndexBuffer>>(rsrcMgr);
    gpuDataPtr->ssboBufferPoolPtr =
        std::make_unique<QueryBufferPool<QueryResultShaderStorageBuffer>>(rsrcMgr);
    gpuDataPtr->indiboBufferPoolPtr =
        std::make_unique<QueryBufferPool<QueryResultIndirectIbo>>(rsrcMgr);
    gpuDataPtr->indvboBufferPoolPtr =
        std::make_unique<QueryBufferPool<QueryResultIndirectVbo>>(rsrcMgr);
  }

  // now initialize the query caches now that everything's been initialized
  polyCacheMap = std::make_unique<SqlPolyQueryCacheMap>(*this, renderPolyCacheBytes);
}

bool RootCache::_isInitialized() const {
  if (!perGpuData.empty()) {
    auto itr = perGpuData.begin();
    // TODO(scb): With the changes to go fully lazy on initialization these subsequent
    // tests are irrelevant, but I'm leaving them for now until QRM and RootCache go
    // through dedicated cleanup passes.
    if ((*itr)->msFramebufferPtr) {
      CHECK(!renderMemBytes || (*itr)->queryResultBufferPtr) << renderMemBytes;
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

void RootCache::clearGpuMemory() {
  // to force proper teardown, we need to clear out the distributed compositor first
  distCompPtr.reset();
  for (auto& gpuDataPtr : perGpuData) {
    gpuDataPtr->_clearResources();
  }
  polyCacheMap.reset();
  compositorPtr.reset();
  perGpuData.clear();

  // clearing the hit-test cache here too because it doesn't make sense to hold on to that
  // cache after all the above is cleared
  renderQueryCacheMap.clear();
}
void RootCache::clearCpuMemory() {
  renderQueryCacheMap.clear();
}

GpuId RootCache::getStartGpuId() const {
  const RootPerGpuDataMap_in_order& inOrder = perGpuData.get<inorder>();
  CHECK(inOrder.size());
  return inOrder[0]->getGpuId();
}

// TODO(scb): A node is either the aggregator or a leaf, but we treat this state as
// if it was configurable per render session. We need to move the aggregator flag
// checks out of QueryRendererContext and into global configuration state.
DistributedRenderBufferCompositor* RootCache::getDistributedCompositor(
    const QueryRendererContext& ctx) {
  RUNTIME_EX_ASSERT(perGpuData.size(),
                    "Cannot get a distributed render compositor. There are no render "
                    "contexts initialized.");

  if (!distCompPtr && ctx.isAggregatorRender()) {
    auto itr = perGpuData.begin();
    auto fbo = (*itr)->getRenderFramebuffer();
    CHECK(fbo->getNumSamples() == 4);  // until [BE-3318] is done
    distCompPtr = std::make_unique<DistributedRenderBufferCompositor>(
        *fbo, render_mgr_.getShaderManager());
    CHECK(distCompPtr);
  }
  return distCompPtr.get();
}

GpuId RootCache::getCompositorGpuId() const {
  RUNTIME_EX_ASSERT(compositorPtr != nullptr,
                    "Cannot get the compositor gpu id. The compositor is uninitialized.");

  return compositorPtr->getDeviceContext().getGpuId();
}

const GfxDriver::ShaderManager& RootCache::getShaderManager() const {
  return render_mgr_.getShaderManager();
}

const QueryRenderer& RootCache::getRenderer() const {
  return render_mgr_.getRenderer();
}

}  // namespace QueryRenderer
