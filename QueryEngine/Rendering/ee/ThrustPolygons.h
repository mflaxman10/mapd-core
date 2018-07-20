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

#ifndef _QUERYENGINE_RENDERING_EE_THRUSTPOLYGONS_H_
#define _QUERYENGINE_RENDERING_EE_THRUSTPOLYGONS_H_

#include <thrust/device_vector.h>
#include <thrust/host_vector.h>

#include <QueryRenderer/Interop/QueryBuffer.h>
#include <Rendering/Renderer/GL/Resources/Enums.h>
#include <Shared/sqltypes.h>

namespace QueryEngine {
namespace Rendering {
namespace thrust {

class PolygonDataConverter {
 public:
  PolygonDataConverter() {}
  ~PolygonDataConverter() {}

  enum class TransformMode { kPassThrough, kLonLatToMercator };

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
                     uint32_t& poly_count);

  //
  // Stage 2
  //
  // This completes the process by populating the given QueryBuffers
  // and returns data structures required for the draw process
  //

  void ConvertStage2(uint32_t row_count,
                     int8_t* query_output_buffer_base_ptr,
                     uint32_t query_output_buffer_stride,
                     uint32_t coords_ptr_buffer_col_idx,
                     uint32_t ring_sizes_ptr_buffer_col_idx,
                     uint32_t bounds_ptr_buffer_col_idx,
                     const TransformMode transformMode,
                     const EncodingType coords_encoding,
                     const std::vector<uint32_t> per_row_data_buffer_col_idxs,
                     const std::vector<uint32_t> per_row_data_buffer_col_offsets,
                     const std::vector<::Rendering::GL::Resources::GLBufferAttrType>
                         per_row_data_buffer_col_types,
                     uint32_t per_row_data_buffer_stride,
                     const ::QueryRenderer::PolyCudaHandles& cuda_handles,
                     std::vector<uint32_t>& active_render_groups,
                     std::vector<uint32_t>& num_rows_per_active_render_group,
                     std::vector<uint32_t>& num_polys_per_active_render_group);

  // vertex transform function pointer type
  using TransformFunctionPtr = void (*)(double&, double&);

 private:
  // device persistent between the two stages
  ::thrust::device_vector<uint32_t> d_sorted_row_index;
  ::thrust::device_vector<uint32_t> d_render_groups;
  ::thrust::device_vector<uint32_t> d_num_verts_per_row;
  ::thrust::device_vector<uint32_t> d_num_polys_per_row;
  ::thrust::device_vector<uint32_t> d_first_vert_per_row;
  ::thrust::device_vector<uint32_t> d_first_poly_per_row;
};

}  // namespace thrust
}  // namespace Rendering
}  // namespace QueryEngine

#endif  // _QUERYENGINE_RENDERING_EE_THRUSTPOLYGONS_H_
