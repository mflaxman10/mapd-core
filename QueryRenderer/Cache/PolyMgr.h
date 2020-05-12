#pragma once

#include <memory>
#include <mutex>
#include <string>

#include <boost/noncopyable.hpp>

#include "QueryRenderer/Interop/Types.h"
#include "QueryRenderer/Types.h"
#include "Shared/ShapeDrawData.h"

class ResultSet;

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
  mutable std::mutex insitu_poly_mutex_;
  GlobalRenderContext& global_context_;
  RenderCmdQueue& command_queue_;
  CudaMgr_Namespace::CudaMgr* cuda_mgr_;

  void setCudaContext(const size_t gpu_index) const;
};

}  // namespace QueryRenderer
