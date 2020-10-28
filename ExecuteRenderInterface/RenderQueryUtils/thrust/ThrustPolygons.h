/*
 * Copyright 2018 MapD Technologies, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#pragma once

#include <memory>

#include "ExecuteRenderInterface/RenderQueryUtils/thrust/TransformMode.h"
#include "GfxDriver/Resources/Enums.h"
#include "QueryRenderer/Interop/InteropBufferHandle.h"
#include "QueryRenderer/Utils/thrust/ThrustExecutionContext.h"
#include "Shared/sqltypes.h"

namespace QueryRenderer {

class PolygonDataConverter {
 public:
  PolygonDataConverter(DataMgrThrustContext&& thrust_context)
      // NOTE: this constructor definition needs to be here in the header (or perhaps a
      // .cpp file) because putting it in the .cu file was causing a ton of warnings about
      // a __host__ function being called by a __host__ __device__ function which has been
      // incredibly difficult to isolate. Ultimately it's due to the
      // std::move(thrust_context), which calls the move constructor of a
      // DataMgrThrustContext, and somewhere down that chain the warning pops its ugly
      // head. The warning is just a compilation warning. The program
      // would abort at runtime if the code path is hit. I attempted to force declare
      // __host__ for every function I could find but nothing resolved it. In any event,
      // doing the std::move here fixes the issue. Unfortunately that caused problems with
      // the forward declaration of InternalThrustState. So to bypass that, state_ is set
      // to nullptr here and lazily initialized when convertStage1() is called
      : thrust_context_(std::move(thrust_context)) {}

  ~PolygonDataConverter() = default;

  //
  // Stage 1
  //
  // Read the Render Groups from the query buffer
  // Create an index array (monotonically increasing)
  // and sort it by Render Group
  // Read the number of Verts and Polys for each row
  // from the query buffer (in sorted index order)
  // Prefix-sum those array and get the totals
  // Return the totals so that buffers can be created
  //

  void ConvertStage1(uint32_t query_row_count,
                     int8_t* query_output_buffer_base_ptr,
                     uint32_t query_output_buffer_stride,
                     uint32_t ring_sizes_ptr_buffer_col_idx,
                     uint32_t render_group_buffer_col_idx,
                     uint32_t& row_count,
                     uint32_t& vert_count,
                     uint32_t& poly_count,
                     int8_t* rings_sizes_buffer_base_ptr = nullptr);

  //
  // Stage 2
  //
  // This completes the process by populating the given QueryBuffers
  // and returns data structures required for the draw process
  //

  void ConvertStage2(
      uint32_t row_count,
      int8_t* query_output_buffer_base_ptr,
      uint32_t query_output_buffer_stride,
      uint32_t coords_ptr_buffer_col_idx,
      uint32_t ring_sizes_ptr_buffer_col_idx,
      uint32_t bounds_ptr_buffer_col_idx,
      const TransformMode transformMode,
      const EncodingType coords_encoding,
      const std::vector<uint32_t> per_row_data_buffer_col_idxs,
      const std::vector<uint32_t> per_row_data_buffer_col_offsets,
      const std::vector<::gfx::BufferAttrType> per_row_data_buffer_col_types,
      uint32_t per_row_data_buffer_stride,
      const PolyInteropBufferHandles& cuda_handles,
      std::vector<uint32_t>& active_render_groups,
      std::vector<uint32_t>& num_rows_per_active_render_group,
      std::vector<uint32_t>& num_polys_per_active_render_group,
      int8_t* bounds_buffer_base_ptr = nullptr,
      int8_t* coords_buffer_base_ptr = nullptr,
      int8_t* rings_buffer_base_ptr = nullptr);

 private:
  DataMgrThrustContext thrust_context_;

  // forward declaring a struct that will hold all the internal state for this class so as
  // not to unnecessarily expose thrust include paths
  struct InternalThrustState;
  struct InternalThrustStateDeleter {
    void operator()(InternalThrustState*);
  };
  std::unique_ptr<InternalThrustState, InternalThrustStateDeleter> state_;
};

}  // namespace QueryRenderer
