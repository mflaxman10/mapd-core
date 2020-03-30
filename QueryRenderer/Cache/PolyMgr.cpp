#include "QueryRenderer/Cache/PolyMgr.h"

#include "CudaMgr/CudaMgr.h"
#include "QueryRenderer/Cache/PolyCache.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/PerGpuData.h"
#include "QueryRenderer/RenderCmdQueue.h"

namespace QueryRenderer {
namespace {

PolyBufferPtrs create_the_poly_table_buffers(const std::string& data_table_name,
                                             const PolyTableByteData& table_byte_data,
                                             RootPerGpuData& gpu_data) {
  PolyBufferPtrs buffer_ptrs;

  auto& tmp_poly_buffer_wk_ptrs =
      gpu_data.createTmpPolyBuffersForDataTable(data_table_name);

  if (table_byte_data.num_vertex_bytes > 0) {
    tmp_poly_buffer_wk_ptrs.verts =
        gpu_data.getVboBufferPool().getInactiveRsrc(*table_byte_data.num_vertex_bytes);
    buffer_ptrs.verts = tmp_poly_buffer_wk_ptrs.verts.lock();
    CHECK(buffer_ptrs.verts);
  }

  if (table_byte_data.num_line_indirect_draw_bytes > 0) {
    tmp_poly_buffer_wk_ptrs.lineDrawStruct =
        gpu_data.getIndVboBufferPool().getInactiveRsrc(
            *table_byte_data.num_line_indirect_draw_bytes);
    buffer_ptrs.lineDrawStruct = tmp_poly_buffer_wk_ptrs.lineDrawStruct.lock();
    CHECK(buffer_ptrs.lineDrawStruct);
  }

  if (table_byte_data.num_poly_indirect_draw_bytes > 0) {
    tmp_poly_buffer_wk_ptrs.polyDrawStruct =
        gpu_data.getIndVboBufferPool().getInactiveRsrc(
            *table_byte_data.num_poly_indirect_draw_bytes);
    buffer_ptrs.polyDrawStruct = tmp_poly_buffer_wk_ptrs.polyDrawStruct.lock();
    CHECK(buffer_ptrs.polyDrawStruct);
  }

  if (table_byte_data.num_bounds_indirect_draw_bytes > 0) {
    tmp_poly_buffer_wk_ptrs.boundsDrawStruct =
        gpu_data.getIndVboBufferPool().getInactiveRsrc(
            *table_byte_data.num_bounds_indirect_draw_bytes);
    buffer_ptrs.boundsDrawStruct = tmp_poly_buffer_wk_ptrs.boundsDrawStruct.lock();
    CHECK(buffer_ptrs.boundsDrawStruct);
  }

  if (table_byte_data.num_ssbo_bytes > 0) {
    tmp_poly_buffer_wk_ptrs.perRowData =
        gpu_data.getSsboBufferPool().getInactiveRsrc(*table_byte_data.num_ssbo_bytes);
    buffer_ptrs.perRowData = tmp_poly_buffer_wk_ptrs.perRowData.lock();
    CHECK(buffer_ptrs.perRowData);
  }

  return buffer_ptrs;
}

void set_the_poly_table_rows_and_polys_per_render_group(
    const std::string& data_table_name,
    RowsAndPolysPerRenderGroupUqPtr&& rows_polys_per_render_group,
    RootPerGpuData& gpu_data) {
  gpu_data.createRowsAndPolysPerRenderGroupForDataTable(
      data_table_name, std::move(rows_polys_per_render_group));
}

void set_the_poly_table_buffer_ready_for_render(const PolyBufferPtrs& poly_buffers,
                                                const QueryDataLayoutShPtr& vert_layout,
                                                const QueryDataLayoutShPtr& ssbo_layout) {
  // NOTE: it is assumed that all bytes allocated are used
  if (poly_buffers.verts) {
    auto used_bytes = poly_buffers.verts->getNumBytes();
    poly_buffers.verts->updatePostQuery(used_bytes);

    if (vert_layout) {
      poly_buffers.verts->setQueryDataLayout(vert_layout, used_bytes, 0);
    }
  }

  if (poly_buffers.perRowData) {
    auto used_bytes = poly_buffers.perRowData->getNumBytes();
    poly_buffers.perRowData->updatePostQuery(used_bytes);

    if (ssbo_layout) {
      poly_buffers.perRowData->setQueryDataLayout(ssbo_layout, used_bytes, 0);
    }
  }

  if (poly_buffers.lineDrawStruct) {
    poly_buffers.lineDrawStruct->updatePostQuery(
        poly_buffers.lineDrawStruct->getNumBytes());
  }

  if (poly_buffers.polyDrawStruct) {
    poly_buffers.polyDrawStruct->updatePostQuery(
        poly_buffers.polyDrawStruct->getNumBytes());
  }

  if (poly_buffers.boundsDrawStruct) {
    poly_buffers.boundsDrawStruct->updatePostQuery(
        poly_buffers.boundsDrawStruct->getNumBytes());
  }
}

}  // namespace

PolyMgr::PolyMgr(GlobalRenderContext& global_context,
                 RenderCmdQueue& command_queue,
                 CudaMgr_Namespace::CudaMgr* cuda_mgr)
    : global_context_(global_context)
    , command_queue_(command_queue)
    , cuda_mgr_(cuda_mgr) {}

bool PolyMgr::hasPolyTableGpuCache(const std::string& poly_table_name,
                                   const size_t gpu_index) const {
  std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);
  return global_context_.hasPolyTableGpuCache(poly_table_name,
                                              global_context_.getGpuId(gpu_index));
}

bool PolyMgr::hasPolyTableGpuCache(const std::string& poly_table_name,
                                   const std::string& sql_str) const {
  std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);
  return global_context_.hasPolyTableGpuCache(poly_table_name, sql_str);
}

bool PolyMgr::hasPolyTableGpuCache(const std::string& poly_table_name,
                                   const std::string& sql_str,
                                   const size_t gpu_index) const {
  std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);
  return global_context_.hasPolyTableGpuCache(
      poly_table_name, sql_str, global_context_.getGpuId(gpu_index));
}

int PolyMgr::getPolyCacheGpuIdx(const std::string& poly_table_name,
                                const OptionalStr& query_str) {
  std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);
  RUNTIME_EX_ASSERT(global_context_.getPolyCacheMapPtr(),
                    "Cannot retrieve gpu idx for poly table \"" + poly_table_name +
                        "\". The poly table cache has been cleared");
  auto gpu_id = global_context_.getPolyCacheMapPtr()->getGpuIdForPolyCache(
      poly_table_name, query_str);
  return gpu_id - global_context_.getStartGpuId();
}

PolyTableByteData PolyMgr::getPolyTableCacheByteInfo(const std::string& poly_table_name,
                                                     const std::string& query_str,
                                                     const size_t gpu_index) const {
  std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);
  RUNTIME_EX_ASSERT(global_context_.getPolyCacheMapPtr(),
                    "Cannot retrieve poly table cache byte info for poly table \"" +
                        poly_table_name + "\" with query: \"" + query_str +
                        "\". The poly table cache has been cleared.");
  return global_context_.getPolyCacheMapPtr()->getPolyBufferByteData(
      global_context_.getGpuId(gpu_index), poly_table_name, query_str);
}

PolyTableDataInfo PolyMgr::getPolyTableCacheDataInfo(const std::string& poly_table_name,
                                                     const std::string& query_str,
                                                     const size_t gpu_index) const {
  std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);
  RUNTIME_EX_ASSERT(global_context_.getPolyCacheMapPtr(),
                    "Cannot retrieve poly table cache info for poly table \"" +
                        poly_table_name + "\" with query: \"" + query_str +
                        "\". The poly table cache has been cleared.");

  return global_context_.getPolyCacheMapPtr()->getPolyBufferData(
      global_context_.getGpuId(gpu_index), poly_table_name, query_str);
}

PolyTableLayoutInfo PolyMgr::getPolyTableCacheLayoutInfo(
    const std::string& poly_table_name,
    const std::string& query_str) const {
  std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);
  RUNTIME_EX_ASSERT(global_context_.getPolyCacheMapPtr(),
                    "Cannot retrieve poly table cache layout info for poly table \"" +
                        poly_table_name + "\" with query: \"" + query_str +
                        "\". The poly table cache has been cleared.");
  return global_context_.getPolyCacheMapPtr()->getPolyBufferLayoutData(poly_table_name,
                                                                       query_str);
}

void PolyMgr::createPolyTableCache(const std::string& poly_table_name,
                                   const std::string& query_str,
                                   const std::shared_ptr<ResultSet>& query_results,
                                   const bool could_run_insitu,
                                   const size_t gpu_index,
                                   const PolyTableByteData& init_table_data,
                                   const QueryDataLayoutShPtr& vert_layout,
                                   const bool use_legacy_cache) {
  // TODO(croot): Is the lock necessary here? Or should we lock on a per-gpu basis?
  std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);

  RUNTIME_EX_ASSERT(
      global_context_.getPolyCacheMapPtr(),
      "Cannot create new poly cache for poly table: \"" + poly_table_name +
          "\" with query: \"" + query_str +
          "\". The poly table cache has been cleared.");  // TODO(croot): create the
                                                          // poly cache lazily?
                                                          // Ultimately we should never
                                                          // reach this error.

  auto const& gpu_data = global_context_.getGpuDataFromIndex(gpu_index);
  command_queue_.submit([&] {
    setCudaContext(gpu_index);
    GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), false);
    try {
      global_context_.getPolyCacheMapPtr()->updateCache(gpu_data.getGpuId(),
                                                        poly_table_name,
                                                        query_str,
                                                        query_results,
                                                        could_run_insitu,
                                                        init_table_data,
                                                        vert_layout,
                                                        nullptr,
                                                        use_legacy_cache);
    } catch (...) {
      global_context_.getPolyCacheMapPtr()->deleteCache(poly_table_name, query_str);
      std::rethrow_exception(std::current_exception());
    }
  });
}

void PolyMgr::updatePolyTableCache(const std::string& poly_table_name,
                                   const std::string& query_str,
                                   const std::shared_ptr<ResultSet>& query_results,
                                   const bool could_run_insitu,
                                   const size_t gpu_index,
                                   const PolyTableByteData& init_table_data,
                                   const QueryDataLayoutShPtr& vert_layout,
                                   const bool use_legacy_cache) {
  command_queue_.submit([&] {
    // TODO(croot): Is the lock necessary here? Or should we lock on a per-gpu basis?
    std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);

    RUNTIME_EX_ASSERT(global_context_.getPolyCacheMapPtr(),
                      "Cannot update new poly cache for poly table: \"" +
                          poly_table_name + "\" with query: \"" + query_str +
                          "\". The poly table cache has been cleared.");

    setCudaContext(gpu_index);
    auto const& gpu_data = global_context_.getGpuDataFromIndex(gpu_index);
    GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), false);

    try {
      global_context_.getPolyCacheMapPtr()->updateCache(gpu_data.getGpuId(),
                                                        poly_table_name,
                                                        query_str,
                                                        query_results,
                                                        could_run_insitu,
                                                        init_table_data,
                                                        vert_layout,
                                                        nullptr,
                                                        use_legacy_cache);
    } catch (...) {
      global_context_.getPolyCacheMapPtr()->deleteCache(poly_table_name, query_str);
      std::rethrow_exception(std::current_exception());
    }
  });
}

void PolyMgr::setPolyTableCacheRowsAndPolysPerRenderGroup(
    const std::string& poly_table_name,
    const std::string& query_str,
    const size_t gpu_index,
    RowsAndPolysPerRenderGroupUqPtr&& rows_and_polys_per_render_group) {
  command_queue_.submit([&] {
    // TODO(croot): Is the lock necessary here? Or should we lock on a per-gpu basis?
    std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);

    auto const& gpu_data = global_context_.getGpuDataFromIndex(gpu_index);

    CHECK(global_context_.getPolyCacheMapPtr());
    setCudaContext(gpu_index);
    GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), false);

    try {
      global_context_.getPolyCacheMapPtr()->setRowsAndPolysPerRenderGroup(
          gpu_data.getGpuId(),
          poly_table_name,
          query_str,
          std::move(rows_and_polys_per_render_group));
    } catch (...) {
      global_context_.getPolyCacheMapPtr()->deleteCache(poly_table_name, query_str);
      std::rethrow_exception(std::current_exception());
    }
  });
}

void PolyMgr::setPolyTableCacheFirstVertPerRow(
    const std::string& poly_table_name,
    const size_t gpu_index,
    FirstVertPerRow&& first_vert_per_row_moved) {
  std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);
  CHECK(global_context_.getPolyCacheMapPtr());
  global_context_.getPolyCacheMapPtr()->setFirstVertPerRow(
      global_context_.getGpuId(gpu_index),
      poly_table_name,
      std::move(first_vert_per_row_moved));
}

const FirstVertPerRow& PolyMgr::getPolyTableCacheFirstVertPerRow(
    const std::string& poly_table_name,
    const size_t gpu_index) const {
  std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);
  CHECK(global_context_.getPolyCacheMapPtr());
  return global_context_.getPolyCacheMapPtr()->getFirstVertPerRow(
      global_context_.getGpuId(gpu_index), poly_table_name);
}

void PolyMgr::deletePolyTableCache(const std::string& poly_table_name,
                                   const std::string& query_str) {
  command_queue_.submit([&] {
    std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);
    if (global_context_.getPolyCacheMapPtr()) {
      global_context_.getPolyCacheMapPtr()->deleteCache(poly_table_name, query_str);
    }
  });

  // TODO(croot): what do we do about any query renderer data tables that might be
  // referencing removed caches? Right now the buffers will be kept around until
  // all those query renderers are configured with different data table references
}

void PolyMgr::deleteAllPolyTableCaches() {
  command_queue_.submit([this] {
    std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);
    if (global_context_.getPolyCacheMapPtr()) {
      global_context_.getPolyCacheMapPtr()->clear();
    }
  });

  // TODO(croot): see TODO in deletePolyTableCache()
}

void PolyMgr::releasePolyTableCacheForRendering(const std::string& poly_table_name,
                                                const std::string& query_str,
                                                const size_t gpu_index,
                                                const QueryDataLayoutShPtr& ssbo_layout) {
  command_queue_.submit([&] {
    // TODO(croot): Is the lock necessary here? Or should we lock on a per-gpu basis?
    std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);

    auto const& gpu_data = global_context_.getGpuDataFromIndex(gpu_index);

    CHECK(global_context_.getPolyCacheMapPtr());
    setCudaContext(gpu_index);
    GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), false);
    try {
      global_context_.getPolyCacheMapPtr()->updateCachePostQuery(
          gpu_data.getGpuId(), poly_table_name, query_str, ssbo_layout);
    } catch (...) {
      global_context_.getPolyCacheMapPtr()->deleteCache(poly_table_name, query_str);
      std::rethrow_exception(std::current_exception());
    }
  });
}

void PolyMgr::bufferPolyTableCacheVertexData(
    const std::string& poly_table_name,
    const std::string& query_str,
    const size_t gpu_index,
    const std::vector<double>& verts,
    const std::optional<uint64_t>& num_vertex_data_bytes) {
  command_queue_.submit([&] {
    std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);

    auto const& gpu_data = global_context_.getGpuDataFromIndex(gpu_index);

    CHECK(global_context_.getPolyCacheMapPtr());
#ifdef HAVE_CUDA
    setCudaContext(gpu_index);
    GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), false);

    PolyCudaHandles poly_cuda_handles;
    try {
      poly_cuda_handles = global_context_.getPolyCacheMapPtr()->getCudaHandlesPreQuery(
          gpu_data.getGpuId(), poly_table_name, query_str);
    } catch (...) {
      global_context_.getPolyCacheMapPtr()->deleteCache(poly_table_name, query_str);
      std::rethrow_exception(std::current_exception());
    }

    if (num_vertex_data_bytes > 0) {
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(poly_cuda_handles.verts.handle),
                   &verts[0],
                   *num_vertex_data_bytes);
    }
#else   // !HAVE_CUDA
    GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), false);

    PolyBufferPtrs poly_buffer_ptrs;
    try {
      poly_buffer_ptrs = global_context_.getPolyCacheMapPtr()->getBufferPtrsPreQuery(
          gpu_data.getGpuId(), poly_table_name, query_str);
    } catch (...) {
      global_context_.getPolyCacheMapPtr()->deleteCache(poly_table_name, query_str);
      std::rethrow_exception(std::current_exception());
    }

    if (num_vertex_data_bytes > 0) {
      auto vbo = poly_buffer_ptrs.verts->getVertexBufferPtr();
      vbo->createWithLayout(const_cast<void*>(reinterpret_cast<const void*>(&verts[0])),
                            *num_vertex_data_bytes,
                            nullptr);
    }
#endif  // HAVE_CUDA
  });
}

void PolyMgr::bufferPolyTableCacheDrawData(
    const std::string& poly_table_name,
    const std::string& query_str,
    const size_t gpu_index,
    const std::vector<::GfxDriver::IndirectDrawVertexData>& line_draw_data,
    const std::vector<::GfxDriver::IndirectDrawVertexData>& poly_draw_data,
    const std::vector<::GfxDriver::IndirectDrawVertexData>& bounds_draw_data,
    const PolyTableByteData& poly_byte_data) {
  command_queue_.submit([&] {
    std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);

    auto& gpu_data = global_context_.getGpuDataFromIndex(gpu_index);

    CHECK(global_context_.getPolyCacheMapPtr());
    setCudaContext(gpu_index);
    GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), false);

#ifdef HAVE_CUDA
    PolyCudaHandles poly_cuda_handles;
    try {
      poly_cuda_handles = global_context_.getPolyCacheMapPtr()->getCudaHandlesPreQuery(
          gpu_data.getGpuId(), poly_table_name, query_str);
    } catch (...) {
      global_context_.getPolyCacheMapPtr()->deleteCache(poly_table_name, query_str);
      std::rethrow_exception(std::current_exception());
    }

    if (poly_byte_data.num_line_indirect_draw_bytes > 0) {
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(poly_cuda_handles.lineDrawStruct.handle),
                   &line_draw_data[0],
                   *poly_byte_data.num_line_indirect_draw_bytes);
    }
    if (poly_byte_data.num_poly_indirect_draw_bytes > 0) {
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(poly_cuda_handles.polyDrawStruct.handle),
                   &poly_draw_data[0],
                   *poly_byte_data.num_poly_indirect_draw_bytes);
    }
    if (poly_byte_data.num_bounds_indirect_draw_bytes > 0) {
      cuMemcpyHtoD(
          reinterpret_cast<CUdeviceptr>(poly_cuda_handles.boundsDrawStruct.handle),
          &bounds_draw_data[0],
          *poly_byte_data.num_bounds_indirect_draw_bytes);
    }
#else   // !HAVE_CUDA
    PolyBufferPtrs poly_buffer_ptrs;
    try {
      poly_buffer_ptrs = global_context_.getPolyCacheMapPtr()->getBufferPtrsPreQuery(
          gpu_data.getGpuId(), poly_table_name, query_str);
    } catch (...) {
      global_context_.getPolyCacheMapPtr()->deleteCache(poly_table_name, query_str);
      std::rethrow_exception(std::current_exception());
    }

    if (poly_byte_data.num_line_indirect_draw_bytes > 0) {
      auto ivbo_lines = poly_buffer_ptrs.lineDrawStruct->getIndirectVboPtr();
      ivbo_lines->create(reinterpret_cast<const void*>(&line_draw_data[0]),
                         *poly_byte_data.num_line_indirect_draw_bytes);
    }
    if (poly_byte_data.num_poly_indirect_draw_bytes > 0) {
      auto ivbo_polys = poly_buffer_ptrs.polyDrawStruct->getIndirectVboPtr();
      ivbo_polys->create(reinterpret_cast<const void*>(&poly_draw_data[0]),
                         *poly_byte_data.num_poly_indirect_draw_bytes);
    }
    if (poly_byte_data.num_bounds_indirect_draw_bytes > 0) {
      auto ivbo_bounds = poly_buffer_ptrs.boundsDrawStruct->getIndirectVboPtr();
      ivbo_bounds->create(reinterpret_cast<const void*>(&bounds_draw_data[0]),
                          *poly_byte_data.num_bounds_indirect_draw_bytes);
    }
#endif  // HAVE_CUDA
  });
}

void PolyMgr::bufferPolyTableCachePerRowData(
    const std::string& poly_table_name,
    const std::string& query_str,
    const size_t gpu_index,
    const std::unique_ptr<char[]>& per_row_data,
    const std::optional<uint64_t>& num_per_row_data_bytes) {
  command_queue_.submit([&] {
    std::lock_guard<std::mutex> poly_lock(poly_cache_mutex_);

    auto& gpu_data = global_context_.getGpuDataFromIndex(gpu_index);

    CHECK(global_context_.getPolyCacheMapPtr());
    setCudaContext(gpu_index);
    GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), false);

#ifdef HAVE_CUDA
    PolyCudaHandles poly_cuda_handles;
    try {
      poly_cuda_handles = global_context_.getPolyCacheMapPtr()->getCudaHandlesPreQuery(
          gpu_data.getGpuId(), poly_table_name, query_str);
    } catch (...) {
      global_context_.getPolyCacheMapPtr()->deleteCache(poly_table_name, query_str);
      std::rethrow_exception(std::current_exception());
    }

    if (num_per_row_data_bytes > 0) {
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(poly_cuda_handles.perRowData.handle),
                   per_row_data.get(),
                   *num_per_row_data_bytes);
    }
#else   // !HAVE_CUDA
    PolyBufferPtrs poly_buffer_ptrs;
    try {
      poly_buffer_ptrs = global_context_.getPolyCacheMapPtr()->getBufferPtrsPreQuery(
          gpu_data.getGpuId(), poly_table_name, query_str);
    } catch (...) {
      global_context_.getPolyCacheMapPtr()->deleteCache(poly_table_name, query_str);
      std::rethrow_exception(std::current_exception());
    }

    if (num_per_row_data_bytes > 0) {
      auto ssbo = poly_buffer_ptrs.perRowData->getShaderStorageBufferPtr();
      ssbo->createWithLayout(
          reinterpret_cast<void*>(per_row_data.get()), *num_per_row_data_bytes, nullptr);
    }
#endif  // HAVE_CUDA
  });
}

void PolyMgr::setCudaContext(const size_t gpu_index) const {
#ifdef HAVE_CUDA
  CHECK(cuda_mgr_);
  cuda_mgr_->setContext(gpu_index);
#endif  // HAVE_CUDA
}

//
// in-situ polys
//

PolyBufferPtrs PolyMgr::createPolyTableInSituBuffers(
    const std::string& poly_table_name,
    const size_t gpu_index,
    const PolyTableByteData& init_table_data) {
  PolyBufferPtrs rtn;
  // creating GPU resources, so must run on the render thread
  command_queue_.submit([&] {
    std::lock_guard<std::mutex> render_lock(insitu_poly_mutex_);
    auto& gpu_data = global_context_.getGpuDataFromIndex(gpu_index);
    cuda_mgr_->setContext(gpu_index);
    GfxDriver::DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), false);
    rtn = create_the_poly_table_buffers(poly_table_name, init_table_data, gpu_data);
  });
  return rtn;
}

PolyCudaHandles PolyMgr::getPolyTableInSituBuffersCudaHandles(
    const PolyBufferPtrs& buffers,
    const size_t gpu_index) {
  PolyCudaHandles rtn;
#ifdef HAVE_CUDA
  // accessing GPU resources, so must run on the render thread
  command_queue_.submit([&] {
    std::lock_guard<std::mutex> render_lock(insitu_poly_mutex_);
    cuda_mgr_->setContext(gpu_index);
    GfxDriver::DeviceContext::ContextGuard ctx_guard(
        &global_context_.getGpuDataFromIndex(gpu_index).getDeviceContext(), false);
    if (buffers.verts) {
      rtn.verts = buffers.verts->getCudaHandlePreQuery();
    }
    if (buffers.perRowData) {
      rtn.perRowData = buffers.perRowData->getCudaHandlePreQuery();
    }
    if (buffers.lineDrawStruct) {
      rtn.lineDrawStruct = buffers.lineDrawStruct->getCudaHandlePreQuery();
    }
    if (buffers.polyDrawStruct) {
      rtn.polyDrawStruct = buffers.polyDrawStruct->getCudaHandlePreQuery();
    }
    if (buffers.boundsDrawStruct) {
      rtn.boundsDrawStruct = buffers.boundsDrawStruct->getCudaHandlePreQuery();
    }
  });
#endif
  return rtn;
}

void PolyMgr::setPolyTableInSituBuffersRowsAndPolysPerRenderGroup(
    const std::string& poly_table_name,
    const size_t gpu_index,
    RowsAndPolysPerRenderGroupUqPtr&& rows_and_polys_per_render_group) {
  std::lock_guard<std::mutex> render_lock(insitu_poly_mutex_);
  set_the_poly_table_rows_and_polys_per_render_group(
      poly_table_name,
      std::move(rows_and_polys_per_render_group),
      global_context_.getGpuDataFromIndex(gpu_index));
}

void PolyMgr::releasePolyTableInSituBuffersForRendering(
    const PolyBufferPtrs& buffers,
    const size_t gpu_index,
    const QueryDataLayoutShPtr& vert_layout,
    const QueryDataLayoutShPtr& ssbo_layout) {
  // accessing GPU resources, so must run on the render thread
  command_queue_.submit([&] {
    std::lock_guard<std::mutex> render_lock(insitu_poly_mutex_);
    cuda_mgr_->setContext(gpu_index);
    GfxDriver::DeviceContext::ContextGuard ctx_guard(
        &global_context_.getGpuDataFromIndex(gpu_index).getDeviceContext(), false);
    set_the_poly_table_buffer_ready_for_render(buffers, vert_layout, ssbo_layout);
  });
}

}  // namespace QueryRenderer
