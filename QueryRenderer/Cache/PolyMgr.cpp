#include "QueryRenderer/Cache/PolyMgr.h"

#include "CudaMgr/CudaMgr.h"
#include "GfxDriver/DeviceContext.h"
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
    tmp_poly_buffer_wk_ptrs.line_draw_struct =
        gpu_data.getIndVboBufferPool().getInactiveRsrc(
            *table_byte_data.num_line_indirect_draw_bytes);
    buffer_ptrs.line_draw_struct = tmp_poly_buffer_wk_ptrs.line_draw_struct.lock();
    CHECK(buffer_ptrs.line_draw_struct);
  }

  if (table_byte_data.num_poly_indirect_draw_bytes > 0) {
    tmp_poly_buffer_wk_ptrs.poly_draw_struct =
        gpu_data.getIndVboBufferPool().getInactiveRsrc(
            *table_byte_data.num_poly_indirect_draw_bytes);
    buffer_ptrs.poly_draw_struct = tmp_poly_buffer_wk_ptrs.poly_draw_struct.lock();
    CHECK(buffer_ptrs.poly_draw_struct);
  }

  if (table_byte_data.num_bounds_indirect_draw_bytes > 0) {
    tmp_poly_buffer_wk_ptrs.bounds_draw_struct =
        gpu_data.getIndVboBufferPool().getInactiveRsrc(
            *table_byte_data.num_bounds_indirect_draw_bytes);
    buffer_ptrs.bounds_draw_struct = tmp_poly_buffer_wk_ptrs.bounds_draw_struct.lock();
    CHECK(buffer_ptrs.bounds_draw_struct);
  }

  if (table_byte_data.num_ssbo_bytes > 0) {
    tmp_poly_buffer_wk_ptrs.per_row_data =
        gpu_data.getSsboBufferPool().getInactiveRsrc(*table_byte_data.num_ssbo_bytes);
    buffer_ptrs.per_row_data = tmp_poly_buffer_wk_ptrs.per_row_data.lock();
    CHECK(buffer_ptrs.per_row_data);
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
    poly_buffers.verts->updateMappedBytesUsedPostQuery(used_bytes);

    if (vert_layout) {
      poly_buffers.verts->setQueryDataLayout(vert_layout, used_bytes, 0);
    }
  }

  if (poly_buffers.per_row_data) {
    auto used_bytes = poly_buffers.per_row_data->getNumBytes();
    poly_buffers.per_row_data->updateMappedBytesUsedPostQuery(used_bytes);

    if (ssbo_layout) {
      poly_buffers.per_row_data->setQueryDataLayout(ssbo_layout, used_bytes, 0);
    }
  }

  if (poly_buffers.line_draw_struct) {
    poly_buffers.line_draw_struct->updateMappedBytesUsedPostQuery(
        poly_buffers.line_draw_struct->getNumBytes());
  }

  if (poly_buffers.poly_draw_struct) {
    poly_buffers.poly_draw_struct->updateMappedBytesUsedPostQuery(
        poly_buffers.poly_draw_struct->getNumBytes());
  }

  if (poly_buffers.bounds_draw_struct) {
    poly_buffers.bounds_draw_struct->updateMappedBytesUsedPostQuery(
        poly_buffers.bounds_draw_struct->getNumBytes());
  }
}

inline void internal_set_cuda_context(CudaMgr_Namespace::CudaMgr* cuda_mgr,
                                      const size_t gpu_index) {
#ifdef HAVE_CUDA
  CHECK(cuda_mgr);
  cuda_mgr->setContext(gpu_index);
#endif  // HAVE_CUDA
}

}  // namespace

PolyMgr::PolyMgr(GlobalRenderContext& global_context,
                 RenderCmdQueue& command_queue,
                 CudaMgr_Namespace::CudaMgr* cuda_mgr)
    : global_context_(global_context)
    , command_queue_(command_queue)
    , cuda_mgr_(cuda_mgr) {}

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
    internal_set_cuda_context(cuda_mgr_, gpu_index);
    gfx::DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), false);
    rtn = create_the_poly_table_buffers(poly_table_name, init_table_data, gpu_data);
  });
  return rtn;
}

PolyInteropBufferHandles PolyMgr::getPolyTableInSituBuffersCudaHandles(
    const PolyBufferPtrs& buffers,
    const size_t gpu_index) {
  PolyInteropBufferHandles rtn;
  // accessing GPU resources, so must run on the render thread
  command_queue_.submit([&] {
    std::lock_guard<std::mutex> render_lock(insitu_poly_mutex_);
    internal_set_cuda_context(cuda_mgr_, gpu_index);
    gfx::DeviceContext::ContextGuard ctx_guard(
        &global_context_.getGpuDataFromIndex(gpu_index).getDeviceContext(), false);
    if (buffers.verts) {
      rtn.vbo_handle = buffers.verts->getHandleForInteropUse();
    }
    if (buffers.per_row_data) {
      rtn.ssbo_handle = buffers.per_row_data->getHandleForInteropUse();
    }
    if (buffers.line_draw_struct) {
      rtn.line_indirect_vbo_handle = buffers.line_draw_struct->getHandleForInteropUse();
    }
    if (buffers.poly_draw_struct) {
      rtn.poly_indirect_vbo_handle = buffers.poly_draw_struct->getHandleForInteropUse();
    }
    if (buffers.bounds_draw_struct) {
      rtn.bounds_indirect_vbo_handle =
          buffers.bounds_draw_struct->getHandleForInteropUse();
    }
  });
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
    internal_set_cuda_context(cuda_mgr_, gpu_index);
    gfx::DeviceContext::ContextGuard ctx_guard(
        &global_context_.getGpuDataFromIndex(gpu_index).getDeviceContext(), false);
    set_the_poly_table_buffer_ready_for_render(buffers, vert_layout, ssbo_layout);
  });
}

}  // namespace QueryRenderer
