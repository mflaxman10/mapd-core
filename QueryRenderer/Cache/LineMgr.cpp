#include "QueryRenderer/Cache/LineMgr.h"

#include "CudaMgr/CudaMgr.h"
#include "QueryRenderer/GlobalRenderContext.h"
#include "QueryRenderer/RenderCmdQueue.h"

namespace QueryRenderer {

namespace {

LineBufferPtrs create_the_line_table_buffers(const std::string& data_table_name,
                                             const LineTableByteData& table_byte_data,
                                             RootPerGpuData& gpu_data) {
  LineBufferPtrs rtn;
  auto& tmp_line_buffer_wk_ptrs =
      gpu_data.createTmpLineBuffersForDataTable(data_table_name);
  if (table_byte_data.num_vertex_bytes > 0) {
    tmp_line_buffer_wk_ptrs.verts =
        gpu_data.getVboBufferPool().getInactiveRsrc(table_byte_data.num_vertex_bytes);
    rtn.verts = tmp_line_buffer_wk_ptrs.verts.lock();
    CHECK(rtn.verts);
  }

  if (table_byte_data.num_index_buffer_bytes > 0) {
    tmp_line_buffer_wk_ptrs.indices = gpu_data.getIboBufferPool().getInactiveRsrc(
        table_byte_data.num_index_buffer_bytes);
    rtn.indices = tmp_line_buffer_wk_ptrs.indices.lock();
    CHECK(rtn.indices);
  }

  if (table_byte_data.num_ssbo_bytes > 0) {
    tmp_line_buffer_wk_ptrs.per_row_data =
        gpu_data.getSsboBufferPool().getInactiveRsrc(table_byte_data.num_ssbo_bytes);
    rtn.per_row_data = tmp_line_buffer_wk_ptrs.per_row_data.lock();
    CHECK(rtn.per_row_data);
  }

  if (table_byte_data.num_indirect_vertex_bytes > 0) {
    tmp_line_buffer_wk_ptrs.indirect_vertex_struct =
        gpu_data.getIndVboBufferPool().getInactiveRsrc(
            table_byte_data.num_indirect_vertex_bytes);
    rtn.indirect_vertex_struct = tmp_line_buffer_wk_ptrs.indirect_vertex_struct.lock();
    CHECK(rtn.indirect_vertex_struct);
  }

  if (table_byte_data.num_indirect_index_bytes > 0) {
    tmp_line_buffer_wk_ptrs.indirect_index_struct =
        gpu_data.getIndIboBufferPool().getInactiveRsrc(
            table_byte_data.num_indirect_index_bytes);
    rtn.indirect_index_struct = tmp_line_buffer_wk_ptrs.indirect_index_struct.lock();
    CHECK(rtn.indirect_index_struct);
  }

  return rtn;
}

void set_the_line_table_buffers_ready_for_render(
    const LineBufferPtrs& line_buffers,
    const QueryDataLayoutShPtr& vert_layout,
    const QueryDataLayoutShPtr& ssbo_layout) {
  // NOTE: it is assumed that all bytes allocated are used
  if (line_buffers.verts) {
    auto used_bytes = line_buffers.verts->getNumBytes();
    line_buffers.verts->updateMappedBytesUsedPostQuery(used_bytes);

    if (vert_layout) {
      line_buffers.verts->setQueryDataLayout(vert_layout, used_bytes, 0);
    }
  } else if (vert_layout && !vert_layout->hasBeenConverted()) {
    vert_layout->convertToBufferLayout();
  }

  if (line_buffers.per_row_data) {
    auto used_bytes = line_buffers.per_row_data->getNumBytes();
    line_buffers.per_row_data->updateMappedBytesUsedPostQuery(used_bytes);

    if (ssbo_layout) {
      line_buffers.per_row_data->setQueryDataLayout(ssbo_layout, used_bytes, 0);
    }
  } else if (ssbo_layout && !ssbo_layout->hasBeenConverted()) {
    ssbo_layout->convertToSSBOLayout();
  }

  if (line_buffers.indices) {
    line_buffers.indices->updateMappedBytesUsedPostQuery(
        line_buffers.indices->getNumBytes());
  }

  if (line_buffers.indirect_vertex_struct) {
    line_buffers.indirect_vertex_struct->updateMappedBytesUsedPostQuery(
        line_buffers.indirect_vertex_struct->getNumBytes());
  }

  if (line_buffers.indirect_index_struct) {
    line_buffers.indirect_index_struct->updateMappedBytesUsedPostQuery(
        line_buffers.indirect_index_struct->getNumBytes());
  }
}
}  // namespace

LineMgr::LineMgr(GlobalRenderContext& global_context,
                 RenderCmdQueue& command_queue,
                 CudaMgr_Namespace::CudaMgr* cuda_mgr,
                 std::mutex& buffer_mutex)
    : global_context_(global_context)
    , command_queue_(command_queue)
    , cuda_mgr_(cuda_mgr)
    , buffer_mutex_(buffer_mutex) {}

void LineMgr::bufferLineData(
    const std::string& vega_data_table_name,
    const std::vector<SqlQueryLineJSONParser::LineDrawBufferData>&
        line_draw_buffer_data_vec,
    const QueryDataLayout::LayoutType& vertex_layout,
    const std::unique_ptr<char[]>& render_query_result_data,
    const size_t num_render_data_bytes,
    const LineTableByteData& line_byte_data,
    const std::vector<gfx::IndirectDrawVertexData>& indir_draw_vbo_data,
    const std::vector<gfx::IndirectDrawIndexData>& indir_draw_ibo_data,
    const QueryDataLayoutShPtr& ssbo_layout,
    const QueryDataLayoutShPtr& vert_layout,
    const bool use_index_buffer,
    const size_t bytes_per_column_type,
    const size_t gpu_index) {
  auto& gpu_data = global_context_.getGpuDataFromIndex(gpu_index);

  // TODO(croot): Is the lock necessary here? Or should we lock on a per-gpu basis?
  std::lock_guard<std::mutex> render_lock(buffer_mutex_);

  command_queue_.submit([&] {
#ifdef HAVE_CUDA
    cuda_mgr_->setContext(gpu_index);
#endif
    gfx::DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), false);

    auto line_data_buffers =
        create_the_line_table_buffers(vega_data_table_name, line_byte_data, gpu_data);

#ifdef HAVE_CUDA
    if (line_data_buffers.verts) {
      auto verts_cuda_handle = line_data_buffers.verts->getHandleForInteropUse();
      size_t cu_vertex_byte_offset = 0;
      for (const auto& line_draw_buffer_data : line_draw_buffer_data_vec) {
        cuMemcpyHtoD(
            reinterpret_cast<CUdeviceptr>(verts_cuda_handle.handle) +
                cu_vertex_byte_offset,
            &(*line_draw_buffer_data.primary_vertices_ptr)[0],
            line_draw_buffer_data.primary_vertices_ptr->size() * bytes_per_column_type);
        cu_vertex_byte_offset +=
            line_draw_buffer_data.primary_vertices_ptr->size() * bytes_per_column_type;
      }
      if (vertex_layout == ::QueryRenderer::QueryDataLayout::LayoutType::SEQUENTIAL) {
        for (const auto& line_draw_buffer_data : line_draw_buffer_data_vec) {
          cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(verts_cuda_handle.handle) +
                           cu_vertex_byte_offset,
                       &(*line_draw_buffer_data.secondary_vertices_ptr)[0],
                       line_draw_buffer_data.secondary_vertices_ptr->size() *
                           bytes_per_column_type);
          cu_vertex_byte_offset += line_draw_buffer_data.secondary_vertices_ptr->size() *
                                   bytes_per_column_type;
        }
      }
    }

    if (use_index_buffer && line_byte_data.num_index_buffer_bytes > 0) {
      CHECK(line_data_buffers.indices);
      auto indices_cuda_handle = line_data_buffers.indices->getHandleForInteropUse();

      size_t cu_index_byte_offset = 0;
      for (const auto& line_draw_buffer_data : line_draw_buffer_data_vec) {
        cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(indices_cuda_handle.handle),
                     &(*line_draw_buffer_data.indices_ptr)[0] + cu_index_byte_offset,
                     line_draw_buffer_data.indices_ptr->size() * sizeof(unsigned int));
        cu_index_byte_offset +=
            line_draw_buffer_data.indices_ptr->size() * sizeof(unsigned int);
      }
    }

    if (line_data_buffers.per_row_data) {
      auto per_row_data_cuda_handle =
          line_data_buffers.per_row_data->getHandleForInteropUse();
      cuMemcpyHtoD(reinterpret_cast<CUdeviceptr>(per_row_data_cuda_handle.handle),
                   render_query_result_data.get(),
                   line_byte_data.num_ssbo_bytes);
    }

    if (line_data_buffers.indirect_vertex_struct) {
      auto indirect_vertex_struct_cuda_handle =
          line_data_buffers.indirect_vertex_struct->getHandleForInteropUse();
      cuMemcpyHtoD(
          reinterpret_cast<CUdeviceptr>(indirect_vertex_struct_cuda_handle.handle),
          &indir_draw_vbo_data[0],
          line_byte_data.num_indirect_vertex_bytes);
    }

    if (use_index_buffer && line_data_buffers.indirect_index_struct) {
      auto indirect_index_struct_cuda_handle =
          line_data_buffers.indirect_index_struct->getHandleForInteropUse();
      cuMemcpyHtoD(
          reinterpret_cast<CUdeviceptr>(indirect_index_struct_cuda_handle.handle),
          &indir_draw_ibo_data[0],
          line_byte_data.num_indirect_index_bytes);
    }
#else   // !HAVE_CUDA
    if (line_data_buffers.verts) {
      auto vbo = line_data_buffers.verts->getVertexBufferPtr();
      size_t vbo_byte_offset = 0;
      for (const auto& line_draw_buffer_data : line_draw_buffer_data_vec) {
        vbo->updateSubDataWithLayout(
            reinterpret_cast<void*>(&(*line_draw_buffer_data.primary_vertices_ptr)[0]),
            line_draw_buffer_data.primary_vertices_ptr->size() * bytes_per_column_type,
            vbo_byte_offset,
            nullptr);
        vbo_byte_offset +=
            line_draw_buffer_data.primary_vertices_ptr->size() * bytes_per_column_type;
      }
      if (vertex_layout == ::QueryRenderer::QueryDataLayout::LayoutType::SEQUENTIAL) {
        for (const auto& line_draw_buffer_data : line_draw_buffer_data_vec) {
          vbo->updateSubDataWithLayout(
              reinterpret_cast<void*>(
                  &(*line_draw_buffer_data.secondary_vertices_ptr)[0]),
              line_draw_buffer_data.secondary_vertices_ptr->size() *
                  bytes_per_column_type,
              vbo_byte_offset,
              nullptr);
          vbo_byte_offset += line_draw_buffer_data.secondary_vertices_ptr->size() *
                             bytes_per_column_type;
        }
      }
    }

    if (line_byte_data.num_index_buffer_bytes > 0) {
      CHECK(line_data_buffers.indices);
      size_t index_buf_size = 0;
      for (const auto& line_draw_buffer_data : line_draw_buffer_data_vec) {
        index_buf_size += line_draw_buffer_data.indices_ptr->size();
      }

      std::vector<unsigned int> index_buf_vec;
      index_buf_vec.reserve(index_buf_size);
      for (const auto& line_draw_buffer_data : line_draw_buffer_data_vec) {
        index_buf_vec.insert(index_buf_vec.end(),
                             line_draw_buffer_data.indices_ptr->begin(),
                             line_draw_buffer_data.indices_ptr->end());
      }
      auto ibo = line_data_buffers.indices->getIndexBufferPtr();
      ibo->create(index_buf_vec);
    }

    if (line_data_buffers.per_row_data) {
      auto ssbo = line_data_buffers.per_row_data->getShaderStorageBufferPtr();
      ssbo->createWithLayout(reinterpret_cast<void*>(render_query_result_data.get()),
                             num_render_data_bytes,
                             nullptr);
    }

    if (line_data_buffers.indirect_vertex_struct) {
      auto indvbo = line_data_buffers.indirect_vertex_struct->getIndirectVboPtr();
      indvbo->create(indir_draw_vbo_data);
    }

    if (use_index_buffer && line_data_buffers.indirect_index_struct) {
      auto indibo = line_data_buffers.indirect_index_struct->getIndirectIboPtr();
      indibo->create(indir_draw_ibo_data);
    }
#endif  // HAVE_CUDA
    set_the_line_table_buffers_ready_for_render(
        line_data_buffers, vert_layout, ssbo_layout);
  });
}

//
// in-situ lines
//

LineBufferPtrs LineMgr::createLineTableInSituBuffers(
    const std::string& line_table_name,
    const size_t gpu_index,
    const LineTableByteData& init_table_data) {
  std::lock_guard<std::mutex> render_lock(line_mutex_);

  auto& gpu_data = global_context_.getGpuDataFromIndex(gpu_index);

  LineBufferPtrs rtn;
  // creating GPU resources, so must run on the render thread
  command_queue_.submit([&] {
    cuda_mgr_->setContext(gpu_index);
    gfx::DeviceContext::ContextGuard ctx_guard(&gpu_data.getDeviceContext(), false);
    rtn = create_the_line_table_buffers(line_table_name, init_table_data, gpu_data);
  });
  return rtn;
}

LineInteropBufferHandles LineMgr::getLineTableInSituBuffersCudaHandles(
    const LineBufferPtrs& line_buffers,
    const size_t gpu_index) {
  std::lock_guard<std::mutex> render_lock(line_mutex_);

  LineInteropBufferHandles rtn;
#ifdef HAVE_CUDA
  // accessing GPU resources, so must run on the render thread
  command_queue_.submit([&] {
    cuda_mgr_->setContext(gpu_index);
    gfx::DeviceContext::ContextGuard ctx_guard(
        &global_context_.getGpuDataFromIndex(gpu_index).getDeviceContext(), false);
    if (line_buffers.verts) {
      rtn.vbo_handle = line_buffers.verts->getHandleForInteropUse();
    }
    if (line_buffers.per_row_data) {
      rtn.ssbo_handle = line_buffers.per_row_data->getHandleForInteropUse();
    }
    if (line_buffers.indirect_vertex_struct) {
      rtn.line_indirect_vbo_handle =
          line_buffers.indirect_vertex_struct->getHandleForInteropUse();
    }
  });
#endif
  return rtn;
}

void LineMgr::releaseLineTableInSituBuffersForRendering(
    const LineBufferPtrs& line_buffers,
    const size_t gpu_index,
    const QueryDataLayoutShPtr& vert_layout,
    const QueryDataLayoutShPtr& ssbo_layout) {
  std::lock_guard<std::mutex> render_lock(line_mutex_);

  // accessing GPU resources, so must run on the render thread
  command_queue_.submit([&] {
    cuda_mgr_->setContext(gpu_index);
    gfx::DeviceContext::ContextGuard ctx_guard(
        &global_context_.getGpuDataFromIndex(gpu_index).getDeviceContext(), false);
    set_the_line_table_buffers_ready_for_render(line_buffers, vert_layout, ssbo_layout);
  });
}

}  // namespace QueryRenderer
