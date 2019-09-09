#pragma once

#include <memory>
#include <mutex>
#include <string>

#include <boost/noncopyable.hpp>

#include "QueryRenderer/Interop/Types.h"
#include "QueryRenderer/Types.h"
#include "Shared/ShapeDrawData.h"

class ResultSet;
class RowSetMemoryOwner;

namespace CudaMgr_Namespace {
class CudaMgr;
}

namespace QueryRenderer {

struct PolyDataPtrs;
struct PolyCudaHandles;
struct PolyBufferPtrs;
struct PolyTableByteData;
struct PolyTableDataInfo;
struct PolyTableLayoutInfo;
class GlobalRenderContext;
class RenderCmdQueue;

class PolyMgr : boost::noncopyable {
 public:
  explicit PolyMgr(GlobalRenderContext& global_context,
                   RenderCmdQueue& command_queue,
                   CudaMgr_Namespace::CudaMgr* cuda_mgr);
  PolyMgr() = delete;

  //
  // cached polys
  //

  bool hasPolyTableGpuCache(const std::string& poly_table_name,
                            const size_t gpu_index) const;
  bool hasPolyTableGpuCache(const std::string& poly_table_name,
                            const std::string& sql_str) const;
  bool hasPolyTableGpuCache(const std::string& poly_table_name,
                            const std::string& sql_str,
                            const size_t gpu_index) const;
  int getPolyCacheGpuIdx(const std::string& poly_table_name,
                         const OptionalStr& query_str = OptionalStr());
  PolyTableByteData getPolyTableCacheByteInfo(const std::string& poly_table_name,
                                              const std::string& query_str,
                                              const size_t gpu_index) const;
  PolyTableDataInfo getPolyTableCacheDataInfo(const std::string& poly_table_name,
                                              const std::string& query_str,
                                              const size_t gpu_index) const;
  PolyTableLayoutInfo getPolyTableCacheLayoutInfo(const std::string& poly_table_name,
                                                  const std::string& query_str) const;
  void createPolyTableCache(const std::string& poly_table_name,
                            const std::string& query_str,
                            const std::shared_ptr<ResultSet>& query_results,
                            const std::shared_ptr<RowSetMemoryOwner>& row_set_mem_owner,
                            const bool could_run_insitu,
                            const size_t gpu_index,
                            const PolyTableByteData& init_table_data,
                            const QueryDataLayoutShPtr& vert_layout,
                            const bool use_legacy_cache);
  void updatePolyTableCache(const std::string& poly_table_name,
                            const std::string& query_str,
                            const std::shared_ptr<ResultSet>& query_results,
                            const std::shared_ptr<RowSetMemoryOwner>& row_set_mem_owner,
                            const bool could_run_insitu,
                            const size_t gpu_index,
                            const PolyTableByteData& init_table_data,
                            const QueryDataLayoutShPtr& vert_layout,
                            const bool use_legacy_cache);
  void deletePolyTableCache(const std::string& poly_table_name,
                            const std::string& query_str = "");
  void deleteAllPolyTableCaches();

  // data for poly draw that is added to the cache after creation
  void setPolyTableCacheRowsAndPolysPerRenderGroup(
      const std::string& poly_table_name,
      const std::string& query_str,
      const size_t gpu_index,
      RowsAndPolysPerRenderGroupUqPtr&& rows_and_polys_per_render_group);
  void setPolyTableCacheFirstVertPerRow(const std::string& poly_table_name,
                                        const size_t gpu_index,
                                        FirstVertPerRow&& first_vert_per_row_moved);

  // accessor for some of that data (the other is pulled by the mark directly)
  const FirstVertPerRow& getPolyTableCacheFirstVertPerRow(
      const std::string& poly_table_name,
      const size_t gpu_index) const;

  // switch poly cache to GL mode for rendering
  void releasePolyTableCacheForRendering(const std::string& poly_table_name,
                                         const std::string& query_str,
                                         const size_t gpu_index,
                                         const QueryDataLayoutShPtr& ssbo_layout);

  // push the cached vertex buffer
  void bufferPolyTableCacheVertexData(const std::string& poly_table_name,
                                      const std::string& query_str,
                                      const size_t gpu_index,
                                      const std::vector<double>& verts,
                                      const ssize_t num_vertex_data_bytes);

  // push the cached indirect draw buffers
  void bufferPolyTableCacheDrawData(
      const std::string& poly_table_name,
      const std::string& query_str,
      const size_t gpu_index,
      const std::vector<GfxDriver::GL::IndirectDrawVertexData>& line_draw_data,
      const std::vector<GfxDriver::GL::IndirectDrawVertexData>& poly_draw_data,
      const std::vector<GfxDriver::GL::IndirectDrawVertexData>& bound_draw_data,
      const PolyTableByteData& poly_byte_data);

  // push the cached SSBO
  void bufferPolyTableCachePerRowData(const std::string& poly_table_name,
                                      const std::string& query_str,
                                      const size_t gpu_index,
                                      const std::unique_ptr<char[]>& per_row_data,
                                      const ssize_t num_per_row_data_bytes);

  //
  // in-situ polys
  //

  // create in-situ poly buffers
  // @TODO does this still need the table name for per-table buffer pooling?
  PolyBufferPtrs createPolyTableInSituBuffers(const std::string& poly_table_name,
                                              const size_t gpu_index,
                                              const PolyTableByteData& init_table_data);

  // switch buffers to CUDA mode for Thrust population
  PolyCudaHandles getPolyTableInSituBuffersCudaHandles(const PolyBufferPtrs& buffers,
                                                       const size_t gpu_index);

  // data for poly draw that is added after buffer creation
  void setPolyTableInSituBuffersRowsAndPolysPerRenderGroup(
      const std::string& poly_table_name,
      const size_t gpu_index,
      RowsAndPolysPerRenderGroupUqPtr&& rows_and_polys_per_render_group);

  // release in-situ poly buffers for rendering (INCOMPLETE)
  void releasePolyTableInSituBuffersForRendering(const PolyBufferPtrs& buffers,
                                                 const size_t gpu_index,
                                                 const QueryDataLayoutShPtr& vert_layout,
                                                 const QueryDataLayoutShPtr& ssbo_layout);

 private:
  mutable std::mutex poly_mutex_;
  GlobalRenderContext& global_context_;
  RenderCmdQueue& command_queue_;
  CudaMgr_Namespace::CudaMgr* cuda_mgr_;

  void setCudaContext(const size_t gpu_index) const;
};

}  // namespace QueryRenderer
