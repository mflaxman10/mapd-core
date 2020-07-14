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

#include <thrust/device_vector.h>
#include <thrust/host_vector.h>

#include "DataMgr/Allocators/thrust/TypedThrustAllocator.h"
#include "ExecuteRenderInterface/RenderQueryUtils/thrust/ThrustTransform.h"
#include "GfxDriver/Drivers/GL/Resources/Enums.h"
#include "QueryRenderer/Interop/InteropBufferHandle.h"
#include "QueryRenderer/Utils/thrust/ThrustAllocatorDeviceVector.h"
#include "Shared/sqltypes.h"

namespace QueryEngine {
namespace Rendering {
namespace thrust {

using Data_Namespace::ThrustAllocatorDeviceVector;
using Data_Namespace::TypedThrustAllocator;

class PolygonDataConverter {
 public:
  PolygonDataConverter(QueryRenderer::DataMgrThrustContext&& thrust_context)
      : thrust_context_(std::move(thrust_context))
      , d_sorted_row_index(
            QueryRenderer::make_device_vector_from_context<uint32_t>(thrust_context_))
      , d_render_groups(
            QueryRenderer::make_device_vector_from_context<uint32_t>(thrust_context_))
      , d_num_verts_per_row(
            QueryRenderer::make_device_vector_from_context<uint32_t>(thrust_context_))
      , d_num_polys_per_row(
            QueryRenderer::make_device_vector_from_context<uint32_t>(thrust_context_))
      , d_first_vert_per_row(
            QueryRenderer::make_device_vector_from_context<uint32_t>(thrust_context_))
      , d_first_poly_per_row(
            QueryRenderer::make_device_vector_from_context<uint32_t>(thrust_context_)) {}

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
      const ::QueryRenderer::PolyInteropBufferHandles& cuda_handles,
      std::vector<uint32_t>& active_render_groups,
      std::vector<uint32_t>& num_rows_per_active_render_group,
      std::vector<uint32_t>& num_polys_per_active_render_group,
      int8_t* bounds_buffer_base_ptr = nullptr,
      int8_t* coords_buffer_base_ptr = nullptr,
      int8_t* rings_buffer_base_ptr = nullptr);

 private:
  // device persistent between the two stages
  QueryRenderer::DataMgrThrustContext thrust_context_;
  ThrustAllocatorDeviceVector<uint32_t> d_sorted_row_index;
  ThrustAllocatorDeviceVector<uint32_t> d_render_groups;
  ThrustAllocatorDeviceVector<uint32_t> d_num_verts_per_row;
  ThrustAllocatorDeviceVector<uint32_t> d_num_polys_per_row;
  ThrustAllocatorDeviceVector<uint32_t> d_first_vert_per_row;
  ThrustAllocatorDeviceVector<uint32_t> d_first_poly_per_row;
};

}  // namespace thrust
}  // namespace Rendering
}  // namespace QueryEngine
