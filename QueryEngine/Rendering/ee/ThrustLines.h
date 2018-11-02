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

#ifndef _QUERYENGINE_RENDERING_EE_THRUSTLINES_H_
#define _QUERYENGINE_RENDERING_EE_THRUSTLINES_H_

#include <thrust/device_vector.h>
#include <thrust/host_vector.h>

#include <GfxDriver/Drivers/GL/Resources/Enums.h>
#include <QueryRenderer/Interop/QueryBuffer.h>
#include <Shared/sqltypes.h>

#include "ThrustTransform.h"

namespace QueryEngine {
namespace Rendering {
namespace thrust {

class LineDataConverter {
 public:
  LineDataConverter() {}
  ~LineDataConverter() {}

  //
  // Stage 1
  //
  // Read the Render Groups from the query buffer
  // Create an index array (monotonically increasing)
  // Read the number of Verts and Lines for each row
  // from the query buffer (in sorted index order)
  // Prefix-sum those array and get the totals
  // Return the totals so that buffers can be created
  //

  void ConvertStage1(uint32_t query_row_count,
                     int8_t* query_output_buffer_base_ptr,
                     uint32_t query_output_buffer_stride,
                     uint32_t coords_ptr_buffer_col_idx,
                     const EncodingType coords_encoding,
                     uint32_t& row_count,
                     uint32_t& vert_count,
                     uint32_t& poly_count);

  //
  // Stage 2
  //
  // This completes the process by populating the given QueryBuffers
  // and returns data structures required for the draw process
  //

  void ConvertStage2(
      int8_t* query_output_buffer_base_ptr,
      uint32_t query_output_buffer_stride,
      uint32_t coords_ptr_buffer_col_idx,
      const TransformMode transformMode,
      const EncodingType coords_encoding,
      const std::vector<uint32_t> per_row_data_buffer_col_idxs,
      const std::vector<uint32_t> per_row_data_buffer_col_offsets,
      const std::vector<::GfxDriver::GL::GLBufferAttrType> per_row_data_buffer_col_types,
      uint32_t per_row_data_buffer_stride,
      const ::QueryRenderer::LineCudaHandles& cuda_handles);

 private:
  // device persistent between the two stages
  ::thrust::device_vector<uint32_t> d_valid_row_indices;
  ::thrust::device_vector<uint32_t> d_num_verts_per_valid_row;
  ::thrust::device_vector<uint32_t> d_num_lines_per_valid_row;
  ::thrust::device_vector<uint32_t> d_first_vert_per_valid_row;
  ::thrust::device_vector<uint32_t> d_first_line_per_valid_row;
};

}  // namespace thrust
}  // namespace Rendering
}  // namespace QueryEngine

#endif  // _QUERYENGINE_RENDERING_EE_THRUSTLINES_H_
