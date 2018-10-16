#include <CudaMgr/CudaMgr.h>
#include <GfxDriver/DriverInstance.h>
#include <GfxDriver/Drivers/GL/GLResourceManager.h>
#include <GfxDriver/Drivers/GL/OpenGLContext.h>
#include <GfxDriver/RenderError.h>
#include <GfxDriver/Settings/RendererSettings.h>
#include <GfxDriver/Settings/WindowSettings.h>
#include <GfxDriver/ShaderCompiler/Library.h>

#include "QueryRenderManager.h"
#include "Rendering/DistributedRenderBufferCompositor.h"
#include "Rendering/QueryFramebuffer.h"
#include "Rendering/QueryIdMapPboPool.h"
#include "Rendering/QueryRenderCompositor.h"
#include "Rendering/QueryRenderSMAAPass.h"
#include "RootCache.h"

#include <chrono>

using namespace gl;  // note, we need to do this before importing from cudaGL.h

#ifdef HAVE_CUDA
#include <cuda.h>
#include <cudaGL.h>
#else
#include <Shared/nocuda.h>
#endif  // HAVE_CUDA

namespace QueryRenderer {

namespace {
template <typename T1, typename T2>
void inactivateBuffer(std::shared_ptr<QueryBufferPool<T1>>& bufferPool,
                      std::shared_ptr<T2>& buffer,
                      const bool deleteRsrc) {
  std::weak_ptr<T1> wkptr = std::dynamic_pointer_cast<T1>(buffer);
  buffer = nullptr;
  if (deleteRsrc) {
    bufferPool->deleteRsrc(wkptr);
  } else {
    bufferPool->setRsrcInactive(wkptr);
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
    SqlPolyQueryCacheMap::PerGpuData* gpuData,
    BaseQueryPolyDataTable::PerGpuData* cacheBuffers,
    const bool deleteRsrc) {
  size_t numBytes(0);
  if (cacheBuffers->ssbo) {
    numBytes += cacheBuffers->ssbo->getNumUsedBytes();
    inactivateBuffer(gpuData->ssboPool, cacheBuffers->ssbo, deleteRsrc);
  }

  if (cacheBuffers->ivbo_lines) {
    numBytes += cacheBuffers->ivbo_lines->getNumUsedBytes();
    inactivateBuffer(gpuData->indvboPool, cacheBuffers->ivbo_lines, deleteRsrc);
  }

  if (cacheBuffers->ivbo_polys) {
    numBytes += cacheBuffers->ivbo_polys->getNumUsedBytes();
    inactivateBuffer(gpuData->indvboPool, cacheBuffers->ivbo_polys, deleteRsrc);
  }

  if (cacheBuffers->ivbo_bounds) {
    numBytes += cacheBuffers->ivbo_bounds->getNumUsedBytes();
    inactivateBuffer(gpuData->indvboPool, cacheBuffers->ivbo_bounds, deleteRsrc);
  }

  return numBytes;
}

size_t SqlPolyQueryCacheMap::_inactivatePolyDataTable(
    SqlPolyQueryCacheMap::PerGpuData* gpuData,
    SqlQueryPolyDataTableCacheShPtr& sqlPolyDataTablePtr,
    const bool deleteRsrc) {
  size_t rtn(0);
  if (!sqlPolyDataTablePtr->isEmpty()) {
    auto cacheBuffers = &(sqlPolyDataTablePtr->getQueryBuffers(gpuData->getGpuId()));
    rtn = _inactivatePolyDataTableCaches(gpuData, cacheBuffers, deleteRsrc);
  }
  sqlPolyDataTablePtr->clear();
  return rtn;
}

size_t SqlPolyQueryCacheMap::_inactivatePolyVertCache(
    SqlPolyQueryCacheMap::PerGpuData* gpuData,
    std::shared_ptr<PolyVertCache>& polyVertCache,
    const bool deleteRsrc) {
  size_t numBytes = 0;
  for (auto& item : polyVertCache->sqlCacheMap) {
    auto ptr = item.sqlPolyDataTablePtr;
    numBytes += _inactivatePolyDataTable(gpuData, ptr, deleteRsrc);
  }
  polyVertCache->sqlCacheMap.clear();

  if (polyVertCache->vbo && polyVertCache->vbo.use_count() == 2) {
    numBytes += polyVertCache->vbo->getNumUsedBytes();
    inactivateBuffer(gpuData->vboPool, polyVertCache->vbo, deleteRsrc);
  }

  return numBytes;
}

bool SqlPolyQueryCacheMap::_cleanOldCachesToMakeRoom(
    SqlPolyQueryCacheMap::PerGpuData* gpuData,
    PolyCacheMap* polyTableMap,
    const size_t maxNumBytes,
    const size_t requiredNumBytes,
    const std::chrono::milliseconds& cutoffTime,
    const std::string* polyTableNameToKeep,
    const bool force) {
  if (!force && gpuData->totalCachedUsedBytes + requiredNumBytes <= maxNumBytes) {
    return true;
  }
  auto diff = gpuData->totalCachedUsedBytes + requiredNumBytes - maxNumBytes;

  size_t numBytes(0);
  std::vector<PolyCacheMap::iterator> polyCaches;
  std::unordered_map<
      SqlCache_by_lastTime*,
      std::pair<PolyVertCache*, std::vector<SqlCache_by_lastTime::iterator>>>
      sqlCaches;
  for (auto polycacheitr = gpuData->polyCacheMap.begin();
       polycacheitr != gpuData->polyCacheMap.end();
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
      ::GfxDriver::DeviceContext::ContextGuard ctx_guard(
          gpuData->getDeviceContextShPtr().get(), true);
      numBytes = 0;
      for (auto& itr : polyCaches) {
        polyTableMap->erase((*itr)->polyTableName);
        auto ptr = *itr;
        numBytes += _inactivatePolyVertCache(gpuData, ptr, true);

        LOG_IF(INFO, numBytes > 0)
            << "Purging all poly caches on gpu " << gpuData->getGpuId()
            << " for table: " << (*itr)->polyTableName << " clearing up " << numBytes
            << " bytes. All caches have been idle for too long.";

        gpuData->polyCacheMap.erase(itr);
      }

      for (auto& itr : sqlCaches) {
        for (auto& sqlitr : itr.second.second) {
          auto ptr = sqlitr->sqlPolyDataTablePtr;
          auto sqlNumBytes = _inactivatePolyDataTable(gpuData, ptr, true);
          LOG_IF(INFO, sqlNumBytes > 0)
              << "Purging poly cache: " << ptr->getSqlQueryStrRef() << " on gpu "
              << gpuData->getGpuId() << ". Clearing up " << sqlNumBytes
              << " bytes. Cache has been idle too long.";
          CHECK(sqlNumBytes <= itr.second.first->totalUsedBytes);
          itr.first->erase(sqlitr);
          itr.second.first->totalUsedBytes -= sqlNumBytes;
          numBytes += sqlNumBytes;
        }
      }
      CHECK_LE(numBytes, gpuData->totalCachedUsedBytes);
      CHECK_LE(gpuData->totalCachedUsedBytes, gpuData->totalUsedBytes);
      gpuData->totalCachedUsedBytes -= numBytes;
      gpuData->totalUsedBytes -= numBytes;
    }
    return true;
  }
  return false;
}

void SqlPolyQueryCacheMap::_clearOverflowBuffers(
    SqlPolyQueryCacheMap::PerGpuData* gpuData,
    PolyCacheMap& polyTableMap) {
  size_t numbytes = 0;
  for (auto& item : gpuData->overflowPolyMap) {
    auto ptr = item;
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(
        gpuData->getDeviceContextShPtr().get(), true);
    numbytes += _inactivatePolyVertCache(gpuData, ptr, false);
    PolyCache_by_ptr& polyLookup = polyTableMap.get<CachePolyPtrTag>();
    if (polyLookup.erase(item)) {
      auto itr = gpuData->polyCacheMap.find(item->polyTableName);
      if (itr != gpuData->polyCacheMap.end()) {
        polyTableMap.insert(*itr);
      }
    }
  }
  gpuData->overflowPolyMap.clear();
  CHECK_LE(numbytes, gpuData->totalUsedBytes);
  gpuData->totalUsedBytes -= numbytes;
}

SqlPolyQueryCacheMap::SqlPolyQueryCacheMap(RootCache* prntGpuCache,
                                           const size_t maxCacheBytes)
    : prntGpuCache(prntGpuCache), _maxCacheBytes(maxCacheBytes) {
  for (auto& item : (*prntGpuCache->perGpuData)) {
    _polyCaches.emplace(std::piecewise_construct,
                        std::forward_as_tuple(item->gpuId),
                        std::forward_as_tuple(item));
  }
}

GpuId SqlPolyQueryCacheMap::getGpuIdForPolyTableCache(const std::string& polyTableName) {
  // clear out any old unused caches
  std::chrono::milliseconds cutoffTime = getCurrentTimeMS() - maxRsrcIdleTime;
  for (auto& item : _polyCaches) {
    _cleanOldCachesToMakeRoom(&(item.second),
                              &_polyTableMap,
                              _maxCacheBytes,
                              0,
                              cutoffTime,
                              &polyTableName,
                              true);
  }

  PerGpuData* gpuData = nullptr;
  auto itr = _polyTableMap.find(polyTableName);
  if (itr == _polyTableMap.end()) {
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
  } else {
    gpuData = (*itr)->perGpuDataPtr;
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
  std::shared_ptr<QueryBufferPool<ResultBufferT>>& buffer_pool;
  UpdateBufferCache(const ssize_t in_num_bytes,
                    SqlQueryPolyDataTableCache* in_sql_poly_cache,
                    std::shared_ptr<buffer_type>& in_buffer,
                    std::shared_ptr<QueryBufferPool<ResultBufferT>>& in_buffer_pool)
      : AbstractBufferCache(in_num_bytes, in_sql_poly_cache)
      , buffer(in_buffer)
      , buffer_pool(in_buffer_pool) {}
  ~UpdateBufferCache() {}
  bool hasCurrBuffer() const final { return buffer != nullptr; }
  int64_t currBufferSize() const final {
    return (buffer ? buffer->getNumUsedBytes() : 0);
  }
  virtual void create() final { buffer = buffer_pool->getInactiveRsrc(num_bytes).lock(); }
  virtual void rebuild() final { buffer->rebuild(num_bytes); }
  virtual void release() final {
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
    const RootCacheShPtr& qrmGpuCache,
    const GpuId gpuId,
    const std::string& polyTableName,
    const std::string& queryStr,
    const std::shared_ptr<ResultSet>& resultPtr,
    const std::shared_ptr<RowSetMemoryOwner>& rowSetMemOwnerPtr,
    const bool couldRunInSitu,
    const PolyTableByteData& initTableData,
    const QueryDataLayoutShPtr& vertLayoutPtr,
    const QueryDataLayoutShPtr& ssboLayoutPtr) {
  CHECK(qrmGpuCache.get() == prntGpuCache);

  auto gpuitr = _polyCaches.find(gpuId);
  CHECK(gpuitr != _polyCaches.end());
  auto& gpuData = gpuitr->second;

  auto itr = _polyTableMap.find(polyTableName);
  auto uniqueNumBytes = static_cast<size_t>(std::max(initTableData.numDataBytes, 0L) +
                                            std::max(initTableData.numLineLoopBytes, 0L) +
                                            std::max(initTableData.numPolyBytes, 0L) +
                                            std::max(initTableData.numBoundsBytes, 0L));
  auto totalNumBytes =
      static_cast<size_t>(uniqueNumBytes + std::max(initTableData.numVertBytes, 0L));

  PolyVertCache* polyCache = nullptr;
  SqlQueryPolyDataTableCache* sqlPolyCache = nullptr;
  PolySqlCacheMap::iterator sqlitr;

  bool useCacheBuffers = true;

  if (itr == _polyTableMap.end()) {
    RUNTIME_EX_ASSERT(vertLayoutPtr,
                      "Cannot create a poly query cache for table " + polyTableName +
                          " without a vertex layout ptr");

    if (gpuData.totalCachedUsedBytes + totalNumBytes > _maxCacheBytes) {
      useCacheBuffers = false;
      LOG(INFO) << "Cannot cache " << totalNumBytes << " bytes ("
                << (totalNumBytes - uniqueNumBytes)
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
        new PolyVertCache(&gpuData, polyTableName, !useCacheBuffers));
    CHECK(polyemplaceitr.second);
    auto insertrtn = _polyTableMap.insert(*(polyemplaceitr.first));
    CHECK(insertrtn.second);
    polyCache = (*(polyemplaceitr.first)).get();
    auto sqlemplaceitr = polyCache->sqlCacheMap.emplace(
        SqlQueryPolyDataTableCacheShPtr(new SqlQueryPolyDataTableCache(qrmGpuCache,
                                                                       polyTableName,
                                                                       queryStr,
                                                                       resultPtr,
                                                                       rowSetMemOwnerPtr,
                                                                       couldRunInSitu)));
    CHECK(sqlemplaceitr.second);
    sqlitr = sqlemplaceitr.first;

    LOG_IF(INFO, useCacheBuffers)
        << "Caching " << totalNumBytes << " bytes (" << (totalNumBytes - uniqueNumBytes)
        << " for vbo/ibo) for poly query: " << queryStr << " on gpu " << gpuId;
  } else {
    CHECK((*itr)->perGpuDataPtr == &gpuData);

    PolyCache_by_ptr& cachePolyLookup = gpuData.polyCacheMap.get<CachePolyPtrTag>();
    PolyCache_by_ptr& overflowPolyLookup = gpuData.overflowPolyMap.get<CachePolyPtrTag>();

    auto cacheitr = cachePolyLookup.find(*itr);
    auto overflowitr = overflowPolyLookup.find(*itr);
    decltype(cacheitr)* itrtouse = &cacheitr;
    useCacheBuffers = (cacheitr != cachePolyLookup.end());
    if (!useCacheBuffers) {
      CHECK(overflowitr != overflowPolyLookup.end() && (*itr)->isOverflow);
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
              new PolyVertCache(&gpuData, polyTableName, true));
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

      auto sqlemplaceitr = sqlmap->emplace(SqlQueryPolyDataTableCacheShPtr(
          new SqlQueryPolyDataTableCache(qrmGpuCache,
                                         polyTableName,
                                         queryStr,
                                         resultPtr,
                                         rowSetMemOwnerPtr,
                                         couldRunInSitu)));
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
      std::unique_ptr<AbstractBufferCache>(
          new UpdateBufferCache<QueryResultVertexBuffer>(  // VBO
              initTableData.numVertBytes,
              sqlPolyCache,
              polyCache->vbo,
              gpuData.vboPool)),
      std::unique_ptr<AbstractBufferCache>(
          new UpdateBufferCache<QueryResultShaderStorageBuffer>(  // SSBO
              initTableData.numDataBytes,
              sqlPolyCache,
              cachedBuffers->ssbo,
              gpuData.ssboPool)),
      std::unique_ptr<AbstractBufferCache>(
          new UpdateBufferCache<QueryResultIndirectVbo>(  // IVBO_LINES
              initTableData.numLineLoopBytes,
              sqlPolyCache,
              cachedBuffers->ivbo_lines,
              gpuData.indvboPool)),
      std::unique_ptr<AbstractBufferCache>(
          new UpdateBufferCache<QueryResultIndirectVbo>(  // IVBO_POLYS
              initTableData.numPolyBytes,
              sqlPolyCache,
              cachedBuffers->ivbo_polys,
              gpuData.indvboPool)),
      std::unique_ptr<AbstractBufferCache>(
          new UpdateBufferCache<QueryResultIndirectVbo>(  // IVBO_BOUNDS
              initTableData.numBoundsBytes,
              sqlPolyCache,
              cachedBuffers->ivbo_bounds,
              gpuData.indvboPool))};

  auto currUniqueNumBytes = sqlitr->totalUsedBytes;
  auto currNumBytes =
      bufferCaches[BufferType::VBO]->currBufferSize() + currUniqueNumBytes;

  for (int i = 0; i < BufferType::END; ++i) {
    if (bufferCaches[i]->num_bytes < 0) {
      auto bytes = bufferCaches[i]->currBufferSize();
      totalNumBytes += bytes;
      uniqueNumBytes += (i > BufferType::VBO ? bytes : 0);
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

  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(
      gpuData.getDeviceContextShPtr().get(), true);

  int64_t accumByteDiff = 0;
  for (int i = 0; i < BufferType::END; ++i) {
    accumByteDiff += updateBufferCache(*bufferCaches[i]);
    if (i == BufferType::VBO) {
      if (polyCache->vbo) {
        if (vertLayoutPtr) {
          polyCache->vbo->setQueryDataLayout(
              qrmGpuCache->useInt64, vertLayoutPtr, initTableData.numVertBytes, 0);
        }
        sqlPolyCache->setVboLayout(vertLayoutPtr ? vertLayoutPtr
                                                 : polyCache->vbo->getQueryDataLayout());
      }
      if (cachedBuffers->vbo && cachedBuffers->vbo != polyCache->vbo) {
        // This is an edge case where a new vbo/ibo for a poly table is used. However,
        // this could be problematic because any VAOs that are used for rendering that are
        // using the old vbo/ibo are not notified of this switch and therefore not
        // rebuilt. If a new VAO isn't rebuilt, you could either be using the old vbo/ibo
        // in the render, or an error could be thrown when trying to render from the old
        // vao. I don't think this case should ever happen since the ptrs in cachedBuffer
        // should always be in sync with the polyCache ptrs. However, if this is indeed an
        // edge-case that needs handling, it could be problematic because we have to
        // somehow dirty the buffers in cachedBuffers, but when would that dirty flag be
        // unset? Could not do it here. It would have to be after the buffers are used for
        // rendering. Where to do that is not exactly straight forward. There are places
        // we can do that (in QueryRenderManager.cpp), but it's not worth pursuing right
        // now unless we find out that this is indeed an edge-case needing a resolution.
        LOG(WARNING) << "A new vbo buffer: " << std::hex << polyCache->vbo.get()
                     << " is replacing the vbo: " << cachedBuffers->vbo.get()
                     << " for the poly table \"" << polyTableName
                     << "\". This may not properly rebuild any VAOs referencing the vbo "
                        "that is being replaced.";
      }
      cachedBuffers->vbo = polyCache->vbo;
    } else if (i == BufferType::SSBO) {
      if (ssboLayoutPtr && cachedBuffers->ssbo) {
        cachedBuffers->ssbo->setQueryDataLayout(
            prntGpuCache->useInt64, ssboLayoutPtr, initTableData.numDataBytes, 0);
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
    _clearOverflowBuffers(&(item.second), _polyTableMap);
  }
}

void SqlPolyQueryCacheMap::deleteCache(const std::string& polyTableName,
                                       const std::string& queryStr) {
  auto polyitr = _polyTableMap.find(polyTableName);
  if (polyitr == _polyTableMap.end()) {
    return;
  }

  auto gpuPtr = (*polyitr)->perGpuDataPtr;
  CHECK(gpuPtr);
  auto itr = gpuPtr->polyCacheMap.find(polyTableName);
  if (itr == gpuPtr->polyCacheMap.end()) {
    // if the poly table is not found in the main cache, then it is either found in the
    // overflow area or the poly table is not cached at all.
    // Note that the overflow should always be cleaned-up post-render, so if it does
    // exist in the overflow area, we'll just let the post-render cleanup take care of
    // the delete.
    return;
  }
  ::GfxDriver::DeviceContext::ContextGuard ctx_guard(
      gpuPtr->getDeviceContextShPtr().get(), true);

  size_t numBytes(0);
  if (queryStr.length()) {
    SqlCache_by_sql& sqlLookup = (*itr)->sqlCacheMap.get<CacheSqlTag>();
    auto sqlitr = sqlLookup.find(queryStr);
    if (sqlitr == sqlLookup.end()) {
      return;
    }

    auto ptr = sqlitr->sqlPolyDataTablePtr;
    numBytes = _inactivatePolyDataTable(gpuPtr, ptr, true);
    LOG_IF(INFO, numBytes > 0) << "Purging poly caches for query: " << queryStr
                               << " on gpu " << gpuPtr->getGpuId() << ". Clearing up "
                               << numBytes << " bytes.";
    CHECK(numBytes == sqlitr->totalUsedBytes && numBytes <= (*itr)->totalUsedBytes);
    sqlLookup.erase(sqlitr);
    (*itr)->totalUsedBytes -= numBytes;
  } else {
    auto ptr = *itr;
    numBytes = _inactivatePolyVertCache(gpuPtr, ptr, true);
    LOG_IF(INFO, numBytes > 0) << "Purging poly caches for all queryies for table: "
                               << polyTableName << " on gpu " << gpuPtr->getGpuId()
                               << ". Clearing up " << numBytes << " bytes.";
    _polyTableMap.erase(polyitr);
    gpuPtr->polyCacheMap.erase(itr);
  }

  CHECK_LE(numBytes, gpuPtr->totalCachedUsedBytes);
  CHECK_LE(gpuPtr->totalCachedUsedBytes, gpuPtr->totalUsedBytes);
  gpuPtr->totalCachedUsedBytes -= numBytes;
  gpuPtr->totalUsedBytes -= numBytes;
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
SqlPolyQueryCacheMap::_getSqlItr(SqlPolyQueryCacheMap::PerGpuData* gpuData,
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

  return sqlitr->sqlPolyDataTablePtr->getPolyBufferByteData(gpuId);
}

PolyTableDataInfo SqlPolyQueryCacheMap::getPolyBufferData(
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

  return sqlitr->sqlPolyDataTablePtr->getPolyBufferData(gpuId);
}

PolyTableLayoutInfo SqlPolyQueryCacheMap::getPolyBufferLayoutData(
    const std::string& polyTableName,
    const std::string& queryStr) {
  auto itr = _polyTableMap.find(polyTableName);
  RUNTIME_EX_ASSERT(
      itr != _polyTableMap.end() && itr->use_count() == 2 && (*itr)->perGpuDataPtr,
      "Cannot find poly cached data for table " + polyTableName);

  bool found;
  PolyCacheMap::iterator polyitr;
  SqlCache_by_sql::iterator sqlitr;
  std::tie(found, polyitr, sqlitr) =
      _getSqlItr((*itr)->perGpuDataPtr, polyTableName, queryStr);
  RUNTIME_EX_ASSERT(found,
                    "Cannot find poly cached data for table " + polyTableName +
                        " with sql " + queryStr);

  return sqlitr->sqlPolyDataTablePtr->getPolyBufferLayoutData();
}

PolyCudaHandles SqlPolyQueryCacheMap::getCudaHandlesPreQuery(
    const RootCacheShPtr& qrmGpuCache,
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
    const RootCacheShPtr& qrmGpuCache,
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
    const RootCacheShPtr& qrmGpuCache,
    GpuId gpuId,
    const std::string& polyTableName,
    const std::string& queryStr,
    const RowsAndPolysPerRenderGroup& rowsAndPolysPerRenderGroup) {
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

  sqlitr->sqlPolyDataTablePtr->setRowsAndPolysPerRenderGroup(gpuId,
                                                             rowsAndPolysPerRenderGroup);
}

void SqlPolyQueryCacheMap::setFirstVertPerRow(GpuId gpuId,
                                              const std::string& polyTableName,
                                              FirstVertPerRow&& firstVertPerRowMoved) {
  // find gpu data
  auto gpuitr = _polyCaches.find(gpuId);
  CHECK(gpuitr != _polyCaches.end());
  auto& gpuData = gpuitr->second;

  // find table data
  auto itr = _polyTableMap.find(polyTableName);
  CHECK(itr != _polyTableMap.end());
  CHECK((*itr)->perGpuDataPtr == &gpuData);

  // find poly vert cache
  PolyCache_by_ptr& cachePolyLookup = gpuData.polyCacheMap.get<CachePolyPtrTag>();
  auto cacheitr = cachePolyLookup.find(*itr);
  decltype(cacheitr)* itrtouse = &cacheitr;
  if (cacheitr == cachePolyLookup.end()) {
    PolyCache_by_ptr& overflowPolyLookup = gpuData.overflowPolyMap.get<CachePolyPtrTag>();
    auto overflowitr = overflowPolyLookup.find(*itr);
    CHECK(overflowitr != overflowPolyLookup.end() && (*itr)->isOverflow);
    itrtouse = &overflowitr;
  }
  CHECK(itrtouse);
  PolyVertCache* polyCache = (*itrtouse)->get();
  CHECK(polyCache);

  polyCache->setFirstVertPerRow(std::move(firstVertPerRowMoved));
}

const FirstVertPerRow& SqlPolyQueryCacheMap::getFirstVertPerRow(
    const GpuId gpuId,
    const std::string& polyTableName) {
  // find gpu data
  auto gpuitr = _polyCaches.find(gpuId);
  CHECK(gpuitr != _polyCaches.end());
  auto& gpuData = gpuitr->second;

  // find table data
  auto itr = _polyTableMap.find(polyTableName);
  CHECK(itr != _polyTableMap.end());
  CHECK((*itr)->perGpuDataPtr == &gpuData);

  // find poly vert cache
  PolyCache_by_ptr& cachePolyLookup = gpuData.polyCacheMap.get<CachePolyPtrTag>();
  auto cacheitr = cachePolyLookup.find(*itr);
  decltype(cacheitr)* itrtouse = &cacheitr;
  if (cacheitr == cachePolyLookup.end()) {
    PolyCache_by_ptr& overflowPolyLookup = gpuData.overflowPolyMap.get<CachePolyPtrTag>();
    auto overflowitr = overflowPolyLookup.find(*itr);
    CHECK(overflowitr != overflowPolyLookup.end() && (*itr)->isOverflow);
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
  auto itr = _polyTableMap.find(polyTableName);
  RUNTIME_EX_ASSERT(
      itr != _polyTableMap.end() && itr->use_count() == 2 && (*itr)->perGpuDataPtr,
      "Cannot find poly cached data for table " + polyTableName);

  bool found;
  PolyCacheMap::iterator polyitr;
  SqlCache_by_sql::iterator sqlitr;
  std::tie(found, polyitr, sqlitr) =
      _getSqlItr((*itr)->perGpuDataPtr, polyTableName, queryStr);
  RUNTIME_EX_ASSERT(found,
                    "Cannot find poly cached data for table " + polyTableName +
                        " with sql " + queryStr);

  return sqlitr->sqlPolyDataTablePtr;
}

void SqlPolyQueryCacheMap::notifyCacheRelease(
    const SqlQueryPolyDataTableCacheShPtr& releasedCachePtr,
    const std::string* swapQueryStr) {
  if (!releasedCachePtr) {
    return;
  }

  auto& polyTableName = releasedCachePtr->getPolyTableNameRef();
  auto polyitr = _polyTableMap.find(polyTableName);
  if (polyitr == _polyTableMap.end()) {
    return;
  }

  auto gpuPtr = (*polyitr)->perGpuDataPtr;
  CHECK(gpuPtr);
  auto itr = gpuPtr->polyCacheMap.find(polyTableName);
  if (itr == gpuPtr->polyCacheMap.end()) {
    return;
  }

  auto& queryStr = releasedCachePtr->getSqlQueryStrRef();
  SqlCache_by_sql& sqlLookup = (*itr)->sqlCacheMap.get<CacheSqlTag>();
  auto sqlitr = sqlLookup.find(queryStr);
  if (sqlitr == sqlLookup.end()) {
    return;
  }

  if (sqlitr->sqlPolyDataTablePtr.use_count() == 2) {
    // this means that releasedCachePtr is the last reference to the cache, so the cache
    // can be removed or swapped for another pending query. If this is the last existing
    // cache for the poly table, then we can remove the full cache for the poly table.
    size_t numBytes;

    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(
        gpuPtr->getDeviceContextShPtr().get(), true);

    auto ptr = sqlitr->sqlPolyDataTablePtr;
    if (!swapQueryStr) {
      numBytes = _inactivatePolyDataTable(gpuPtr, ptr, true);
    } else {
      numBytes = _inactivatePolyDataTable(gpuPtr, ptr, false);
    }
    CHECK(numBytes == sqlitr->totalUsedBytes);
    sqlLookup.erase(sqlitr);

    if (sqlLookup.size() == 0 && !swapQueryStr) {
      auto ptr = *itr;
      numBytes += _inactivatePolyVertCache(gpuPtr, ptr, true);
      LOG_IF(INFO, numBytes > 0)
          << "Purging poly caches for table: " << polyTableName << " on gpu "
          << gpuPtr->getGpuId() << " clearing up " << numBytes
          << " bytes. There are no more active sessions rendering this table.";
      _polyTableMap.erase(polyitr);
      gpuPtr->polyCacheMap.erase(itr);
      CHECK(gpuPtr->overflowPolyMap.find(polyTableName) == gpuPtr->overflowPolyMap.end());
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

void SqlPolyQueryCacheMap::notifyCacheToBeUsed(const std::string& tableName,
                                               const std::string& queryStr) {
  auto itr = _polyTableMap.find(tableName);
  RUNTIME_EX_ASSERT(itr != _polyTableMap.end(),
                    "Cannot find poly cache data for table \"" + tableName +
                        "\". Cannot update last used time.");

  CHECK_EQ(itr->use_count(), 2);
  CHECK((*itr)->perGpuDataPtr);

  bool found;
  PolyCacheMap::iterator polyitr;
  SqlCache_by_sql::iterator sqlitr;
  std::tie(found, polyitr, sqlitr) =
      _getSqlItr((*itr)->perGpuDataPtr->polyCacheMap, tableName, queryStr);
  if (!found) {
    std::tie(found, polyitr, sqlitr) =
        _getSqlItr((*itr)->perGpuDataPtr->overflowPolyMap, tableName, queryStr);
  }

  RUNTIME_EX_ASSERT(found,
                    "Cannot find poly cache data for table \"" + tableName +
                        "\" with sql \"" + queryStr +
                        "\". Cannot update last used time.");

  auto& sqlLookup = (*polyitr)->sqlCacheMap.get<CacheSqlTag>();
  sqlLookup.modify(sqlitr, ChangeLastUsedTime());
}

bool SqlPolyQueryCacheMap::hasCache(const std::string& tableName) const {
  auto itr = _polyTableMap.find(tableName);
  return itr != _polyTableMap.end() && itr->use_count() == 2 && (*itr)->perGpuDataPtr &&
         ((*itr)->perGpuDataPtr->polyCacheMap.find(tableName) !=
              (*itr)->perGpuDataPtr->polyCacheMap.end() ||
          (*itr)->perGpuDataPtr->overflowPolyMap.find(tableName) !=
              (*itr)->perGpuDataPtr->overflowPolyMap.end());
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
  auto itr = _polyTableMap.find(tableName);
  if (itr == _polyTableMap.end() || itr->use_count() != 2 || !(*itr)->perGpuDataPtr) {
    return false;
  }

  bool found;
  PolyCacheMap::iterator polyitr;
  SqlCache_by_sql::iterator sqlitr;
  std::tie(found, polyitr, sqlitr) =
      _getSqlItr((*itr)->perGpuDataPtr->polyCacheMap, tableName, queryStr);
  if (!found) {
    std::tie(found, polyitr, sqlitr) =
        _getSqlItr((*itr)->perGpuDataPtr->overflowPolyMap, tableName, queryStr);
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

const uint16_t NonProjectionRenderQueryCacheMap::maxQueryTime = 250;  // in ms

const std::chrono::milliseconds NonProjectionRenderQueryCacheMap::maxCacheIdleTime =
    std::chrono::milliseconds(300000);  // 5 minutes, in ms
const TableId NonProjectionRenderQueryCacheMap::emptyTableId = -1;

NonProjectionRenderQueryCacheMap::UpdateCacheResults::UpdateCacheResults(
    const std::shared_ptr<ResultSet>& results,
    const std::vector<TargetMetaInfo>&& resultsRowShape,
    const size_t numBytes,
    bool updateTime)
    : new_results(results)
    , new_results_row_shape(resultsRowShape)
    , new_size(numBytes)
    , update_time(updateTime) {
  new_time = getCurrentTimeMS();
}

void NonProjectionRenderQueryCacheMap::UpdateCacheResults::operator()(
    NPRQueryCacheShPtr& renderCache) {
  if (update_time) {
    renderCache->lastUsedTime = new_time;
  }
  renderCache->results = std::move(new_results);
  renderCache->resultsRowShape = std::move(new_results_row_shape);
  renderCache->cachedBytes = new_size;
}

void NonProjectionRenderQueryCacheMap::UpdateCacheGeoReturnType::operator()(
    NPRQueryCacheShPtr& renderCache) {
  if (renderCache->results &&
      renderCache->results->getGeoReturnType() != geo_return_type_) {
    renderCache->results->setGeoReturnType(geo_return_type_);
  }
}

TableId NonProjectionRenderQueryCacheMap::_getNextUnusedTableId() {
  auto startId = emptyTableId - 1;  // start at id -2
  auto itr = _queryResultMap.rbegin();
  while (itr != _queryResultMap.rend() && startId == (*itr)->tableId) {
    startId = (*itr)->tableId - 1;
    itr++;
  }
  return startId;
}

void NonProjectionRenderQueryCacheMap::_purgeUnusedCaches() {
  size_t cnt = 0;
  size_t removedBytes = 0;
  auto itr = _queryResultMap.begin();
  for (; itr != _queryResultMap.end();) {
    if (itr->use_count() == 1) {
      // no one else is referencing the cache, so it can be removed
      cnt++;
      LOG(INFO) << "NonProjectionRenderQueryCacheMap: purging results for query \""
                << (*itr)->sqlStr << "\". Cache id: " << (*itr)->tableId
                << ". Freeing up " << (*itr)->cachedBytes
                << " bytes. Remaining use_count: " << (*itr)->results.use_count();
      removedBytes += (*itr)->cachedBytes;
      itr = _queryResultMap.erase(itr);
    } else {
      itr++;
    }
  }

  _totalCachedBytes -= removedBytes;
}

NPRQueryCacheShPtr NonProjectionRenderQueryCacheMap::addQueryResultToCache(
    const std::string& sqlStr,
    const std::shared_ptr<ResultSet>& results,
    const std::vector<TargetMetaInfo>&& resultRowShape,
    const std::shared_ptr<std::vector<DBTableInfo>>& usedTablesInQuery,
    const bool couldRunInSitu) {
  // TODO(croot): make thread safe?

  _purgeUnusedCaches();

  auto numBytes = numBytesFromResults(results);

  // TODO(croot): if an error is thrown, what happens to results (which should be called
  // with a std::move())
  RUNTIME_EX_ASSERT(numBytes + _totalCachedBytes <= _maxTotalCachedBytes,
                    "Can't add the query results to the render cache for hit-testing. "
                    "The results are  " +
                        std::to_string(numBytes) + " in size, but there's only " +
                        std::to_string(_maxTotalCachedBytes - _totalCachedBytes) +
                        " unused bytes remaining in the cache.");

  auto& cacheMapBySql = _queryResultMap.get<SqlStrTag>();
  auto itr = cacheMapBySql.find(sqlStr);
  RUNTIME_EX_ASSERT(itr == cacheMapBySql.end(),
                    "The sql \"" + sqlStr +
                        "\" already exists in the cache. If there are new results, call "
                        "NonProjectionRenderQueryCacheMap::updateQueryResultsInCache()");

  auto tableId = _getNextUnusedTableId();
  CHECK(_queryResultMap.find(tableId) == _queryResultMap.end());

  auto rtnpair =
      _queryResultMap.emplace(new NonProjectionRenderQueryCache(tableId,
                                                                sqlStr,
                                                                numBytes,
                                                                results,
                                                                std::move(resultRowShape),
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

NPRQueryCacheShPtr NonProjectionRenderQueryCacheMap::addQueryOnlyToCache(
    const std::string& sqlStr,
    const std::shared_ptr<std::vector<DBTableInfo>>& usedTablesInQuery,
    const bool couldRunInSitu) {
  // TODO(croot): make thread safe?

  _purgeUnusedCaches();

  auto& cacheMapBySql = _queryResultMap.get<SqlStrTag>();
  auto itr = cacheMapBySql.find(sqlStr);
  RUNTIME_EX_ASSERT(
      itr == cacheMapBySql.end(),
      "The sql \"" + sqlStr +
          "\" already exists in the cache. If there query is fast and can run standalone "
          "on hittests, "
          "then run NonProjectionRenderQueryCacheMap::removeQueryResultsFromCache()");

  auto tableId = _getNextUnusedTableId();
  CHECK(_queryResultMap.find(tableId) == _queryResultMap.end());

  auto rtnpair = _queryResultMap.emplace(
      new NonProjectionRenderQueryCache(tableId,
                                        sqlStr,
                                        0,
                                        nullptr,
                                        std::vector<TargetMetaInfo>(),
                                        usedTablesInQuery,
                                        couldRunInSitu));
  CHECK(rtnpair.second);

  return *(rtnpair.first);
}

NPRQueryCacheShPtr NonProjectionRenderQueryCacheMap::updateQueryResultsInCache(
    const std::string& sqlStr,
    const std::shared_ptr<ResultSet>& results,
    const std::vector<TargetMetaInfo>&& resultRowShape) {
  // TODO(croot): make thread safe?
  _purgeUnusedCaches();
  auto& cacheMapBySql = _queryResultMap.get<SqlStrTag>();
  auto itr = cacheMapBySql.find(sqlStr);

  RUNTIME_EX_ASSERT(
      itr != cacheMapBySql.end(),
      "A render query result cache for sql \"" + sqlStr + "\" does not exist.");

  auto numBytes = numBytesFromResults(results);
  auto currBytes = (*itr)->cachedBytes;

  // TODO(croot): if an error is thrown, what happens to results (which should be called
  // with a std::move())
  RUNTIME_EX_ASSERT(
      _totalCachedBytes - currBytes + numBytes <= _maxTotalCachedBytes,
      "Can't updated new query results to the render cache for hit-testing. The results "
      "are  " +
          std::to_string(numBytes) + " in size, but there's only " +
          std::to_string(_maxTotalCachedBytes - _totalCachedBytes + (*itr)->cachedBytes) +
          " unused bytes remaining in the cache.");

  cacheMapBySql.modify(itr,
                       UpdateCacheResults(results, std::move(resultRowShape), numBytes));
  _totalCachedBytes += (numBytes - currBytes);

  return *itr;
}

NPRQueryCacheShPtr NonProjectionRenderQueryCacheMap::updateQueryResultsInCache(
    const TableId tableId,
    const std::shared_ptr<ResultSet>& results,
    const std::vector<TargetMetaInfo>&& resultRowShape) {
  // TODO(croot): make thread safe?
  _purgeUnusedCaches();
  auto itr = _queryResultMap.find(tableId);

  RUNTIME_EX_ASSERT(itr != _queryResultMap.end(),
                    "A render query result cache for table id: " +
                        std::to_string(tableId) + " does not exist.");

  auto numBytes = numBytesFromResults(results);
  auto currBytes = (*itr)->cachedBytes;

  // TODO(croot): if an error is thrown, what happens to results (which should be called
  // with a std::move())
  RUNTIME_EX_ASSERT(
      _totalCachedBytes - currBytes + numBytes <= _maxTotalCachedBytes,
      "Can't updated new query results to the render cache for hit-testing. The results "
      "are  " +
          std::to_string(numBytes) + " in size, but there's only " +
          std::to_string(_maxTotalCachedBytes - _totalCachedBytes + (*itr)->cachedBytes) +
          " unused bytes remaining in the cache.");

  _queryResultMap.modify(
      itr, UpdateCacheResults(results, std::move(resultRowShape), numBytes));
  _totalCachedBytes += (numBytes - currBytes);

  return *itr;
}

NPRQueryCacheShPtr NonProjectionRenderQueryCacheMap::removeQueryResultsFromCache(
    const TableId tableId) {
  // TODO(croot): make thread safe?
  _purgeUnusedCaches();
  auto itr = _queryResultMap.find(tableId);

  RUNTIME_EX_ASSERT(itr != _queryResultMap.end(),
                    "A render query result cache for table id: " +
                        std::to_string(tableId) + " does not exist.");

  auto bytes = (*itr)->cachedBytes;
  _queryResultMap.modify(itr,
                         UpdateCacheResults(nullptr, std::vector<TargetMetaInfo>(), 0));
  _totalCachedBytes -= bytes;

  return *itr;
}

NPRQueryCacheShPtr NonProjectionRenderQueryCacheMap::removeQueryResultsFromCache(
    const std::string& sqlStr) {
  // TODO(croot): make thread safe?
  _purgeUnusedCaches();
  auto& cacheMapBySql = _queryResultMap.get<SqlStrTag>();
  auto itr = cacheMapBySql.find(sqlStr);

  RUNTIME_EX_ASSERT(
      itr != cacheMapBySql.end(),
      "A render query result cache for sql \"" + sqlStr + "\" does not exist.");

  auto bytes = (*itr)->cachedBytes;
  cacheMapBySql.modify(itr,
                       UpdateCacheResults(nullptr, std::vector<TargetMetaInfo>(), 0));

  _totalCachedBytes -= bytes;

  return *itr;
}

void NonProjectionRenderQueryCacheMap::clear() {
  _queryResultMap.clear();
  _totalCachedBytes = 0;
}

bool NonProjectionRenderQueryCacheMap::hasQueryCache(const std::string& sqlStr) {
  _purgeUnusedCaches();
  auto& cacheMapBySql = _queryResultMap.get<SqlStrTag>();
  return cacheMapBySql.find(sqlStr) != cacheMapBySql.end();
}

bool NonProjectionRenderQueryCacheMap::hasQueryCache(const TableId tableId) {
  _purgeUnusedCaches();
  return _queryResultMap.find(tableId) != _queryResultMap.end();
}

std::string NonProjectionRenderQueryCacheMap::getQueryForCache(
    const TableId tableId) const {
  auto itr = _queryResultMap.find(tableId);
  RUNTIME_EX_ASSERT(itr != _queryResultMap.end(),
                    "A render query result cache for table id " +
                        std::to_string(tableId) + " does not exist.");
  return (*itr)->sqlStr;
}

const DBTableInfo& NonProjectionRenderQueryCacheMap::getQueryCachePrimaryTableInfoRef(
    const TableId tableId) const {
  auto itr = _queryResultMap.find(tableId);
  RUNTIME_EX_ASSERT(itr != _queryResultMap.end(),
                    "A render query result cache for table id " +
                        std::to_string(tableId) + " does not exist.");
  return (*itr)->getPrimaryTableInfoRef();
}

bool NonProjectionRenderQueryCacheMap::canFitResults(
    const std::shared_ptr<ResultSet>& newResults) {
  _purgeUnusedCaches();
  auto numBytes = numBytesFromResults(newResults);
  return _totalCachedBytes + numBytes <= _maxTotalCachedBytes;
}

bool NonProjectionRenderQueryCacheMap::canFitUpdatedResults(
    const std::string& sqlStr,
    const std::shared_ptr<ResultSet>& updatedResults) {
  _purgeUnusedCaches();
  auto& cacheMapBySql = _queryResultMap.get<SqlStrTag>();
  auto itr = cacheMapBySql.find(sqlStr);

  RUNTIME_EX_ASSERT(
      itr != cacheMapBySql.end(),
      "A render query result cache for sql \"" + sqlStr + "\" does not exist.");

  auto numBytes = numBytesFromResults(updatedResults);
  return _totalCachedBytes + numBytes - (*itr)->cachedBytes <= _maxTotalCachedBytes;
}

bool NonProjectionRenderQueryCacheMap::canFitUpdatedResults(
    const TableId tableId,
    const std::shared_ptr<ResultSet>& updatedResults) {
  _purgeUnusedCaches();
  auto itr = _queryResultMap.find(tableId);

  RUNTIME_EX_ASSERT(itr != _queryResultMap.end(),
                    "A render query result cache for table id: " +
                        std::to_string(tableId) + " does not exist.");

  auto numBytes = numBytesFromResults(updatedResults);
  return _totalCachedBytes + numBytes - (*itr)->cachedBytes <= _maxTotalCachedBytes;
}

std::tuple<ResultSet*, std::vector<TargetMetaInfo>*, bool>
NonProjectionRenderQueryCacheMap::getQueryCacheResults(
    const TableId tableId,
    const ResultSet::GeoReturnType geo_return_type) const {
  auto itr = _queryResultMap.find(tableId);
  RUNTIME_EX_ASSERT(itr != _queryResultMap.end(),
                    "A render query result cache for table id " +
                        std::to_string(tableId) + " does not exist.");
  _queryResultMap.modify(itr, UpdateCacheGeoReturnType(geo_return_type));
  return std::make_tuple(
      (*itr)->results.get(), &(*itr)->resultsRowShape, (*itr)->isProjectionQuery());
}

namespace {
inline size_t getDefaultWidth() {
  return 1024;
}
inline size_t getDefaultHeight() {
  return 1024;
}
}  // namespace

RootCache::RootCache(const int32_t numGpus,
                     const int32_t startGpu,
                     const size_t renderMemBytes,
                     const size_t renderPolyCacheBytes,
                     const size_t numSamples,
                     const size_t maxCacheSize)
    : perGpuData(new RootPerGpuDataMap())
    , numGpus(numGpus)
    , startGpu(startGpu)
    , renderMemBytes(renderMemBytes)
    , renderPolyCacheBytes(renderPolyCacheBytes)
    , numSamples(numSamples)
    , renderQueryCacheMap(maxCacheSize) {}

RootCache::~RootCache() {
  // clear out the compositors first
  CHECK_LE(compositorPtr.use_count(), 1);
  if (compositorPtr) {
    auto deviceContext = compositorPtr->getDeviceContext();
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(deviceContext, false);
    compositorPtr = nullptr;
  }

  CHECK_LE(distCompPtr.use_count(), 1);
  if (distCompPtr) {
    auto deviceContext = distCompPtr->getDeviceContext();
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(deviceContext, false);
    distCompPtr = nullptr;
  }
}

void RootCache::init(QueryRenderManager* qrm, GfxDriver::DriverInstanceShPtr gfxDriver) {
  using WindowSettings = ::GfxDriver::Settings::WindowSettings;
  using RendererSettings = ::GfxDriver::Settings::RendererSettings;
  using IntSetting = ::GfxDriver::Settings::IntSetting;
  using StrSetting = ::GfxDriver::Settings::StrSetting;
  using IntConstant = ::GfxDriver::Settings::IntConstant;

  auto cudaMgr = qrm->getCudaMgr();

#ifdef HAVE_CUDA
  CHECK(cudaMgr);
  uint32_t cudaDeviceCount;
  std::vector<CUdevice> cudaDevices(::GfxDriver::maxRenderDevices);
#endif

  int32_t maxNumGpus = static_cast<int32_t>(gfxDriver->getNumGpus());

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
        numGpus <= static_cast<int32_t>(cudaMgr->deviceProperties.size()),
        "There's a synchronization issue between CUDA/GL devices. CudaMgr num devices: " +
            std::to_string(cudaMgr->deviceProperties.size()) +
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

  RootPerGpuDataShPtr gpuDataPtr;
  uint32_t endDevice = startGpu + numGpus;
  uint32_t startDevice = startGpu;

  useInt64 =
      gfxDriver->queryCapability(::GfxDriver::DriverCapability::Int64VertexAttribs);

  for (uint32_t i = startDevice; i < endDevice; ++i) {
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(nullptr, true);

    windowSettings.setStrSetting(StrSetting::NAME, windowName + std::to_string(i));
    rendererSettings.setIntSetting(IntSetting::GPU_ID, i);

    auto itr = perGpuData->emplace(new RootPerGpuData(i));

    gpuDataPtr = *itr.first;
    // TODO(scb): deviceID
    gpuDataPtr->deviceContextPtr =
        gfxDriver->createDeviceContext(windowSettings, rendererSettings);

    auto deviceContextPtr = gpuDataPtr->deviceContextPtr;
    CHECK(deviceContextPtr != nullptr);

    ctx_guard.activate(deviceContextPtr.get());

#if defined(HAVE_CUDA) && defined(MAPDGL)
    cuGLGetDevices(&cudaDeviceCount,
                   &cudaDevices[0],
                   ::GfxDriver::maxRenderDevices,
                   CU_GL_DEVICE_LIST_ALL);
    CHECK(cudaDeviceCount == 1) << "Expected 1 compatible cuda device for gl context "
                                << i << " but got " << cudaDeviceCount;
    RUNTIME_EX_ASSERT(cudaDevices[0] == cudaMgr->deviceProperties[i - startDevice].device,
                      "There's a synchronization issue between CUDA/OpenGL devices");
#endif
  }

  initCachesAndRsrcs(qrm);
}

void RootCache::initCachesAndRsrcs(QueryRenderManager* qrm) {
  auto cudaMgr = qrm->getCudaMgr();
  uint32_t endDevice = startGpu + numGpus;
  uint32_t startDevice = startGpu;
  RootPerGpuDataShPtr gpuDataPtr;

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

    auto itr = perGpuData->find(i);
    CHECK(itr != perGpuData->end());
    gpuDataPtr = *itr;

    CHECK(gpuDataPtr->deviceContextPtr != nullptr);

    auto deviceContext = gpuDataPtr->deviceContextPtr.get();
    auto rsrcMgr = dynamic_cast<::GfxDriver::GL::OpenGLContext*>(deviceContext)
                       ->getResourceManager();
    ::GfxDriver::DeviceContext::ContextGuard ctx_guard(deviceContext, true);

    if (i == startDevice && numGpus > 1) {
      compositorPtr.reset(new QueryRenderCompositor(
          qrm,
          gpuDataPtr->deviceContextPtr,
          defaultWidth,
          defaultHeight,
          numSamples,
          true,
          // TODO(croot): do depth testing/stenciling in the compositor.
          false,
          false,
          useInt64));
    }

    gpuDataPtr->queryResultBufferPtr =
        (renderMemBytes
             ? std::make_shared<QueryResultVertexBuffer>(rsrcMgr.get(), renderMemBytes)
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
    gpuDataPtr->aaFramebufferPtr = std::make_shared<QueryFramebuffer>(
        deviceContext, defaultWidth, defaultHeight, true, false, false, 1);

    gpuDataPtr->smaaPassPtr = std::make_shared<QueryRenderSMAAPass>(
        gpuDataPtr->deviceContextPtr,
        defaultWidth,
        defaultHeight,
        numSamples,
        QueryRenderSMAAPass::SMAA_QUALITY_PRESET::HIGH,
        QueryRenderSMAAPass::SMAA_EDGE_DETECTION_TYPE::LUMA);

    if (compositorPtr) {
      const bool overrideCompositorDepth = true;
      const bool overrideCompositorStencil = true;
      gpuDataPtr->msFramebufferPtr =
          std::make_shared<QueryFramebuffer>(compositorPtr.get(),
                                             deviceContext,
                                             true,
                                             &overrideCompositorDepth,
                                             &overrideCompositorStencil);
    } else {
      gpuDataPtr->msFramebufferPtr = std::make_shared<QueryFramebuffer>(
          deviceContext, defaultWidth, defaultHeight, true, true, true, numSamples);
    }

    gpuDataPtr->pboPoolUIntPtr =
        std::make_shared<QueryIdMapPboPool<unsigned int>>(rsrcMgr);
    gpuDataPtr->pboPoolIntPtr = std::make_shared<QueryIdMapPboPool<int>>(rsrcMgr);

    gpuDataPtr->vboBufferPoolPtr =
        std::make_shared<QueryBufferPool<QueryResultVertexBuffer>>(rsrcMgr);
    gpuDataPtr->iboBufferPoolPtr =
        std::make_shared<QueryBufferPool<QueryResultIndexBuffer>>(rsrcMgr);
    gpuDataPtr->ssboBufferPoolPtr =
        std::make_shared<QueryBufferPool<QueryResultShaderStorageBuffer>>(rsrcMgr);
    gpuDataPtr->indiboBufferPoolPtr =
        std::make_shared<QueryBufferPool<QueryResultIndirectIbo>>(rsrcMgr);
    gpuDataPtr->indvboBufferPoolPtr =
        std::make_shared<QueryBufferPool<QueryResultIndirectVbo>>(rsrcMgr);
  }

  // now initialize the query caches now that everything's been initialized
  polyCacheMap.reset(new SqlPolyQueryCacheMap(this, renderPolyCacheBytes));
}

bool RootCache::isInitialized() const {
  if (!perGpuData || !perGpuData->size()) {
    return false;
  }
  auto itr = perGpuData->begin();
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
  return false;
}

void RootCache::clearGpuMemory() {
  // to force proper teardown, we need to clear out the distributed compositor first
  CHECK_LE(distCompPtr.use_count(), 1);
  distCompPtr.reset();
  for (auto& gpuDataPtr : *perGpuData) {
    gpuDataPtr->_clearResources();
  }
  CHECK_LE(polyCacheMap.use_count(), 1);
  polyCacheMap.reset();
  CHECK_LE(compositorPtr.use_count(), 1);
  compositorPtr.reset();
  perGpuData->clear();

  // clearing the hit-test cache here too because it doesn't make sense to hold on to that
  // cache after all the above is cleared
  renderQueryCacheMap.clear();
}
void RootCache::clearCpuMemory() {
  renderQueryCacheMap.clear();
}

GpuId RootCache::getStartGpuId() const {
  RootPerGpuDataMap_in_order& inOrder = perGpuData->get<inorder>();
  CHECK(inOrder.size());
  return inOrder[0]->gpuId;
}

DistributedRenderBufferCompositorShPtr RootCache::getDistributedCompositorPtr() {
  RUNTIME_EX_ASSERT(perGpuData && perGpuData->size(),
                    "Cannot get a distributed render compositor. There are no render "
                    "contexts initialized.");
  if (!distCompPtr) {
    auto itr = perGpuData->begin();
    auto fbo = (*itr)->msFramebufferPtr;
    if (fbo->getNumSamples() > 1) {
      // hijack the framebuffer used for anti-aliasing
      // as the distributed framebuffer since it will have 1 sample and won't be used
      // during anti-aliasing passes during distributed compositing
      fbo = (*itr)->aaFramebufferPtr;
    }
    RUNTIME_EX_ASSERT(fbo && fbo->getNumSamples() == 1,
                      "Cannot create distributed render buffer compositor. Framebuffer "
                      "to use for the compositor has " +
                          std::to_string(fbo->getNumSamples()) +
                          " samples. It needs to be a 1 sample fbo.");
    distCompPtr.reset(new DistributedRenderBufferCompositor(fbo, useInt64));
  }
  return distCompPtr;
}

GpuId RootCache::getCompositorGpuId() const {
  RUNTIME_EX_ASSERT(compositorPtr != nullptr,
                    "Cannot get the compositor gpu id. The compositor is uninitialized.");

  auto deviceContext = compositorPtr->getDeviceContext();
  CHECK(deviceContext);
  return deviceContext->getGpuId();
}

}  // namespace QueryRenderer
