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

#include "Shared/Logger.h"
#include "ThrustLines.h"

#include <GfxDriver/RenderError.h>
#include <QueryEngine/GpuRtConstants.h>

#include <thrust/binary_search.h>
#include <thrust/copy.h>
#include <thrust/execution_policy.h>
#include <thrust/fill.h>
#include <thrust/functional.h>
#include <thrust/iterator/zip_iterator.h>
#include <thrust/replace.h>
#include <thrust/scan.h>
#include <thrust/sequence.h>
#include <thrust/sort.h>
#include <thrust/transform.h>
#include <thrust/tuple.h>

#include <float.h>  // for DBL_MAX

namespace QueryEngine {
namespace Rendering {
namespace thrust {

//
// THRUST FUNCTORS
//

namespace {

struct GetValidRowIndexFunctor {
  int8_t* _query_output_buffer_base_ptr;
  uint32_t _query_output_buffer_stride;
  uint32_t _coords_num_idx;
  uint32_t _coords_bytes_to_verts_shift;

  GetValidRowIndexFunctor(int8_t* query_output_buffer_base_ptr,
                          uint32_t query_output_buffer_stride,
                          uint32_t coords_ptr_idx,
                          uint32_t coords_bytes_to_verts_shift)
      : _query_output_buffer_base_ptr(query_output_buffer_base_ptr)
      , _query_output_buffer_stride(query_output_buffer_stride)
      , _coords_num_idx(coords_ptr_idx + 1)
      , _coords_bytes_to_verts_shift(coords_bytes_to_verts_shift) {}

  template <typename Tuple>
  __host__ __device__ void operator()(Tuple t) {
    // inputs
    uint32_t row_index = ::thrust::get<0>(t);

    // row base
    int8_t* p_row_bytes =
        _query_output_buffer_base_ptr + (row_index * _query_output_buffer_stride);
    int64_t* p_row_values = reinterpret_cast<int64_t*>(p_row_bytes);

    // key (first value)
    int64_t key = *p_row_values;

    // coords num bytes
    // buffer 64-bit value can be cast down to uint32_t
    uint32_t num_coords_bytes = (uint32_t)p_row_values[_coords_num_idx];
    uint32_t num_verts = num_coords_bytes >> _coords_bytes_to_verts_shift;

    // valid index
    uint32_t valid_row_index;
    if (key == EMPTY_KEY_64 || num_verts < 2) {
      // invalid key or insufficient verts, sort to the end
      valid_row_index = UINT32_MAX;
    } else {
      // valid row, use this index
      valid_row_index = row_index;
    }

    // outputs
    ::thrust::get<1>(t) = valid_row_index;
  }
};

struct GetNumVertsAndLinesFunctor {
  int8_t* _query_output_buffer_base_ptr;
  uint32_t _query_output_buffer_stride;
  uint32_t _coords_num_idx;
  uint32_t _coords_bytes_to_verts_shift;

  GetNumVertsAndLinesFunctor(int8_t* query_output_buffer_base_ptr,
                             uint32_t query_output_buffer_stride,
                             uint32_t coords_ptr_idx,
                             uint32_t coords_bytes_to_verts_shift)
      : _query_output_buffer_base_ptr(query_output_buffer_base_ptr)
      , _query_output_buffer_stride(query_output_buffer_stride)
      , _coords_num_idx(coords_ptr_idx + 1)
      , _coords_bytes_to_verts_shift(coords_bytes_to_verts_shift) {}

  template <typename Tuple>
  __host__ __device__ void operator()(Tuple t) {
    // inputs
    uint32_t valid_row_index = ::thrust::get<0>(t);

    // compute total number of verts for this row
    uint32_t vert_count = 0;

    // row base
    int8_t* p_row_bytes =
        _query_output_buffer_base_ptr + (valid_row_index * _query_output_buffer_stride);
    int64_t* p_row_values = reinterpret_cast<int64_t*>(p_row_bytes);

    // coords num bytes
    // buffer 64-bit value can be cast down to uint32_t
    uint32_t num_coords_bytes = (uint32_t)p_row_values[_coords_num_idx];
    uint32_t num_verts = num_coords_bytes >> _coords_bytes_to_verts_shift;

    // verts per line
    vert_count += num_verts;

    // repeats (one at the start, one at the end)
    vert_count += 2;

    // outputs
    ::thrust::get<1>(t) = vert_count;
    ::thrust::get<2>(t) = 1;  // one LINESTRING per row for now
  }
};

struct CopyAndTransformVertexDataFunctor {
  int8_t* _query_output_buffer_base_ptr;
  uint32_t _query_output_buffer_stride;
  uint32_t _coords_ptr_idx;
  EncodingType _coords_encoding;
  uint32_t _coords_bytes_to_verts_shift;

  double* _pd_vertex_data;

  TransformFunctionPtr _transform_function_ptr;

  CopyAndTransformVertexDataFunctor(int8_t* query_output_buffer_base_ptr,
                                    uint32_t query_output_buffer_stride,
                                    uint32_t coords_ptr_idx,
                                    double* pd_vertex_data,
                                    TransformFunctionPtr transform_function_ptr,
                                    EncodingType coords_encoding)
      : _query_output_buffer_base_ptr(query_output_buffer_base_ptr)
      , _query_output_buffer_stride(query_output_buffer_stride)
      , _coords_ptr_idx(coords_ptr_idx)
      , _pd_vertex_data(pd_vertex_data)
      , _transform_function_ptr(transform_function_ptr)
      , _coords_encoding(coords_encoding) {}

  template <typename Tuple>
  __host__ __device__ void operator()(Tuple t) {
    // inputs
    uint32_t valid_row_index = ::thrust::get<0>(t);
    uint32_t this_first_vert_per_row = ::thrust::get<1>(t);
    uint32_t this_num_verts_per_row = ::thrust::get<2>(t);

    // row base
    int8_t* p_row_bytes =
        _query_output_buffer_base_ptr + (valid_row_index * _query_output_buffer_stride);
    int64_t* p_row_values = reinterpret_cast<int64_t*>(p_row_bytes);

    // coords ptr
    // buffer 64-bit value is the ptr
    // source values are double/int32_t so cast the ptr to that
    double* p_coords_uncompressed =
        reinterpret_cast<double*>(p_row_values[_coords_ptr_idx]);
    int32_t* p_coords_compressed =
        reinterpret_cast<int32_t*>(p_row_values[_coords_ptr_idx]);

    // copy coords to verts
    uint32_t vertex_data_idx = this_first_vert_per_row * 2;
    uint32_t coords_index = 0;
    uint32_t vertex_index = vertex_data_idx + 2;  // leave space to repeat first
    uint32_t num_original_verts = this_num_verts_per_row - 2;  // only copy this many

    // are we compressed or uncompressed?
    if (_coords_encoding == kENCODING_GEOINT) {
      for (uint32_t i = 0; i < num_original_verts; i++) {
        int32_t xc = p_coords_compressed[coords_index++];
        int32_t yc = p_coords_compressed[coords_index++];
        double x = (180.0 / double(INT32_MAX)) * double(xc);
        double y = (90.0 / double(INT32_MAX)) * double(yc);
        if (_transform_function_ptr)
          _transform_function_ptr(x, y);
        _pd_vertex_data[vertex_index++] = x;
        _pd_vertex_data[vertex_index++] = y;
      }
    } else {
      for (uint32_t i = 0; i < num_original_verts; i++) {
        double x = p_coords_uncompressed[coords_index++];
        double y = p_coords_uncompressed[coords_index++];
        if (_transform_function_ptr)
          _transform_function_ptr(x, y);
        _pd_vertex_data[vertex_index++] = x;
        _pd_vertex_data[vertex_index++] = y;
      }
    }

    // repeat first vert
    _pd_vertex_data[vertex_data_idx] = _pd_vertex_data[vertex_data_idx + 2];
    _pd_vertex_data[vertex_data_idx + 1] = _pd_vertex_data[vertex_data_idx + 3];

    // repeat last vert
    _pd_vertex_data[vertex_index] = _pd_vertex_data[vertex_index - 2];
    _pd_vertex_data[vertex_index + 1] = _pd_vertex_data[vertex_index - 1];
  }
};

struct BuildDrawDataFunctor {
  uint32_t* _pd_line_draw_data;

  BuildDrawDataFunctor(uint32_t* pd_line_draw_data)
      : _pd_line_draw_data(pd_line_draw_data) {}

  template <typename Tuple>
  __host__ __device__ void operator()(Tuple t) {
    // inputs
    uint32_t output_row_index = ::thrust::get<0>(t);
    uint32_t this_first_vert_per_row = ::thrust::get<1>(t);
    uint32_t this_num_verts_per_row = ::thrust::get<2>(t);

    // indirect draw struct start indices
    uint32_t line_index = output_row_index * 4;

    // typedef  struct {
    //    uint  count;
    //    uint  instanceCount;
    //    uint  first;
    //    uint  baseInstance;
    // } DrawArraysIndirectCommand;

    if (this_num_verts_per_row > 0) {
      // line draw data
      _pd_line_draw_data[line_index++] = this_num_verts_per_row;
      _pd_line_draw_data[line_index++] = 1;
      _pd_line_draw_data[line_index++] = this_first_vert_per_row;
      _pd_line_draw_data[line_index++] = 0;
    } else {
      // empty line draw data
      _pd_line_draw_data[line_index++] = 0;
      _pd_line_draw_data[line_index++] = 0;
      _pd_line_draw_data[line_index++] = 0;
      _pd_line_draw_data[line_index++] = 0;
    }
  }
};

struct BuildPerRowDataFunctor {
  int8_t* _query_output_buffer_base_ptr;
  uint32_t _query_output_buffer_stride;
  int8_t* _pd_per_row_data;
  uint32_t _per_row_buffer_stride;
  uint32_t _per_row_buffer_num_cols;
  uint32_t* _pd_per_row_buffer_col_idxs;
  uint32_t* _pd_per_row_buffer_col_offsets;
  uint32_t* _pd_per_row_buffer_col_types;

  BuildPerRowDataFunctor(int8_t* query_output_buffer_base_ptr,
                         uint32_t query_output_buffer_stride,
                         int8_t* pd_per_row_data,
                         uint32_t per_row_buffer_stride,
                         uint32_t per_row_buffer_num_cols,
                         uint32_t* pd_per_row_buffer_col_idxs,
                         uint32_t* pd_per_row_buffer_col_offsets,
                         uint32_t* pd_per_row_buffer_col_types)
      : _query_output_buffer_base_ptr(query_output_buffer_base_ptr)
      , _query_output_buffer_stride(query_output_buffer_stride)
      , _pd_per_row_data(pd_per_row_data)
      , _per_row_buffer_stride(per_row_buffer_stride)
      , _per_row_buffer_num_cols(per_row_buffer_num_cols)
      , _pd_per_row_buffer_col_idxs(pd_per_row_buffer_col_idxs)
      , _pd_per_row_buffer_col_offsets(pd_per_row_buffer_col_offsets)
      , _pd_per_row_buffer_col_types(pd_per_row_buffer_col_types) {}

  template <typename Tuple>
  __host__ __device__ void operator()(Tuple t) {
    uint32_t valid_row_index = ::thrust::get<0>(t);
    uint32_t output_row_index = ::thrust::get<1>(t);

    // row base
    int8_t* p_row_bytes =
        _query_output_buffer_base_ptr + (valid_row_index * _query_output_buffer_stride);
    int64_t* p_row_values = reinterpret_cast<int64_t*>(p_row_bytes);

    // output base
    int8_t* p_output_bytes =
        _pd_per_row_data + (output_row_index * _per_row_buffer_stride);

    // outputs
    // @TODO simon.eves
    // is there a more efficient implementation?
    // also need to implement the rowid/projection-query logic... how?
    for (uint32_t i = 0; i < _per_row_buffer_num_cols; i++) {
      switch (_pd_per_row_buffer_col_types[i]) {
        case (uint32_t)::GfxDriver::BufferAttrType::kInt: {
          // cast to int32
          int64_t* p_row_value_int64 = p_row_values + _pd_per_row_buffer_col_idxs[i];
          int32_t* p_output_int32 = reinterpret_cast<int32_t*>(
              p_output_bytes + _pd_per_row_buffer_col_offsets[i]);
          *p_output_int32 = (int32_t)(*p_row_value_int64);
          break;
        }
        case (uint32_t)::GfxDriver::BufferAttrType::kUint: {
          // cast to uint32
          uint64_t* p_row_value_uint64 =
              reinterpret_cast<uint64_t*>(p_row_values + _pd_per_row_buffer_col_idxs[i]);
          uint32_t* p_output_uint32 = reinterpret_cast<uint32_t*>(
              p_output_bytes + _pd_per_row_buffer_col_offsets[i]);
          *p_output_uint32 = (uint32_t)(*p_row_value_uint64);
          break;
        }
        case (uint32_t)::GfxDriver::BufferAttrType::kInt64: {
          // copy int64
          int64_t* p_row_value_int64 = p_row_values + _pd_per_row_buffer_col_idxs[i];
          int64_t* p_output_int64 = reinterpret_cast<int64_t*>(
              p_output_bytes + _pd_per_row_buffer_col_offsets[i]);
          *p_output_int64 = *p_row_value_int64;
          break;
        }
        case (uint32_t)::GfxDriver::BufferAttrType::kUint64: {
          // copy uint64
          uint64_t* p_row_value_uint64 =
              reinterpret_cast<uint64_t*>(p_row_values + _pd_per_row_buffer_col_idxs[i]);
          uint64_t* p_output_uint64 = reinterpret_cast<uint64_t*>(
              p_output_bytes + _pd_per_row_buffer_col_offsets[i]);
          *p_output_uint64 = *p_row_value_uint64;
          break;
        }
        case (uint32_t)::GfxDriver::BufferAttrType::kFloat: {
          // cast double to float
          double* p_row_value_double =
              reinterpret_cast<double*>(p_row_values + _pd_per_row_buffer_col_idxs[i]);
          float* p_output_float = reinterpret_cast<float*>(
              p_output_bytes + _pd_per_row_buffer_col_offsets[i]);
          *p_output_float = (float)(*p_row_value_double);
          break;
        }
        case (uint32_t)::GfxDriver::BufferAttrType::kDouble: {
          // copy double
          double* p_row_value_double =
              reinterpret_cast<double*>(p_row_values + _pd_per_row_buffer_col_idxs[i]);
          double* p_output_double = reinterpret_cast<double*>(
              p_output_bytes + _pd_per_row_buffer_col_offsets[i]);
          *p_output_double = *p_row_value_double;
          break;
        }
        default:
          break;
      }
    }
  }
};

}  // end namespace

//
// MAIN CLASS
//

void LineDataConverter::ConvertStage1(uint32_t query_row_count,
                                      int8_t* query_output_buffer_base_ptr,
                                      uint32_t query_output_buffer_stride,
                                      uint32_t coords_ptr_buffer_col_idx,
                                      const EncodingType coords_encoding,
                                      uint32_t& row_count,
                                      uint32_t& vert_count,
                                      uint32_t& line_count) {
  // how many bits to shift to convert from num bytes to num verts
  // compressed is four bytes per value, eight bytes per vert, shift 3
  // uncompressed is eight bytes per value, sixteen bytes per vert, shift 4
  uint32_t coords_bytes_to_verts_shift = (coords_encoding == kENCODING_GEOINT) ? 3 : 4;

  //
  // SIZE THIS
  //

  try {
    d_valid_row_indices.resize(query_row_count);
  } catch (std::bad_alloc& e) {
    std::string msg = "In-Situ Line Data Conversion ran out of GPU memory (query rows " +
                      std::to_string(query_row_count) + ", " + e.what() + ")";
    throw GfxDriver::OutOfGpuMemoryError(msg);
  } catch (::thrust::system_error& e) {
    std::string msg = "In-Situ Line Data Conversion suffered an error (query rows " +
                      std::to_string(query_row_count) + ", " + e.what() + ")";
    throw std::runtime_error(msg);
  }

  //
  // GET COMPACTED VALID ROW INDICES
  //

  // pull array of either valid or invalid indices
  ::thrust::counting_iterator<uint32_t> row_index_it(0);
  ::thrust::for_each(
      ::thrust::make_zip_iterator(
          ::thrust::make_tuple(row_index_it, d_valid_row_indices.begin())),
      ::thrust::make_zip_iterator(::thrust::make_tuple(row_index_it + query_row_count,
                                                       d_valid_row_indices.end())),
      GetValidRowIndexFunctor(::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
                              query_output_buffer_stride,
                              coords_ptr_buffer_col_idx,
                              coords_bytes_to_verts_shift));

  // sort (invalid sorted to the end)
  ::thrust::sort(
      ::thrust::device, d_valid_row_indices.begin(), d_valid_row_indices.end());

  // valid count is index of first invalid
  auto firstInvalidRowIt = ::thrust::lower_bound(::thrust::device,
                                                 d_valid_row_indices.begin(),
                                                 d_valid_row_indices.end(),
                                                 UINT32_MAX);
  row_count = firstInvalidRowIt - d_valid_row_indices.begin();

  //
  // ANY NON-EMPTY ROWS?
  //

  if (row_count == 0) {
    vert_count = 0;
    line_count = 0;
    // not an error
    return;
  }

  //
  // RESIZE THE VALID INDICES ARRAY (discard all beyond row_count) AND SIZE THE REST
  //

  try {
    d_valid_row_indices.resize(row_count);
    d_num_verts_per_valid_row.resize(row_count);
    d_num_lines_per_valid_row.resize(row_count);
    d_first_vert_per_valid_row.resize(row_count);
    d_first_line_per_valid_row.resize(row_count);
  } catch (std::bad_alloc& e) {
    std::string msg = "In-Situ Line Data Conversion ran out of GPU memory (valid rows " +
                      std::to_string(row_count) + ", " + e.what() + ")";
    throw GfxDriver::OutOfGpuMemoryError(msg);
  } catch (::thrust::system_error& e) {
    std::string msg = "In-Situ Line Data Conversion suffered an error (valid rows " +
                      std::to_string(row_count) + ", " + e.what() + ")";
    throw std::runtime_error(msg);
  }

  //
  // GET NUM VERTS AND LINES PER ROW
  //

  // run the functor
  ::thrust::for_each(
      ::thrust::make_zip_iterator(
          ::thrust::make_tuple(d_valid_row_indices.begin(),
                               d_num_verts_per_valid_row.begin(),
                               d_num_lines_per_valid_row.begin())),
      ::thrust::make_zip_iterator(::thrust::make_tuple(d_valid_row_indices.end(),
                                                       d_num_verts_per_valid_row.end(),
                                                       d_num_lines_per_valid_row.end())),
      GetNumVertsAndLinesFunctor(::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
                                 query_output_buffer_stride,
                                 coords_ptr_buffer_col_idx,
                                 coords_bytes_to_verts_shift));

  //
  // COMPUTE FIRST VERTS AND LINES PER ROW AND TOTAL VERTS AND LINES
  //

  // the firsts will be in sorted order, which is what we want
  // we need an exclusive-scan in each case but this does not compute
  // the final total, so we have to add back on the num of the last row

  ::thrust::exclusive_scan(d_num_verts_per_valid_row.begin(),
                           d_num_verts_per_valid_row.end(),
                           d_first_vert_per_valid_row.begin());

  vert_count = d_first_vert_per_valid_row[row_count - 1] +
               d_num_verts_per_valid_row[row_count - 1];

  ::thrust::exclusive_scan(d_num_lines_per_valid_row.begin(),
                           d_num_lines_per_valid_row.end(),
                           d_first_line_per_valid_row.begin());

  line_count = d_first_line_per_valid_row[row_count - 1] +
               d_num_lines_per_valid_row[row_count - 1];
}

void LineDataConverter::ConvertStage2(
    int8_t* query_output_buffer_base_ptr,
    uint32_t query_output_buffer_stride,
    uint32_t coords_ptr_buffer_col_idx,
    const TransformMode transform_mode,
    const EncodingType coords_encoding,
    const std::vector<uint32_t> per_row_data_buffer_col_idxs,
    const std::vector<uint32_t> per_row_data_buffer_col_offsets,
    const std::vector<::GfxDriver::BufferAttrType> per_row_data_buffer_col_types,
    uint32_t per_row_data_buffer_stride,
    const ::QueryRenderer::LineCudaHandles& cuda_handles) {
  //
  // GET RAW BUFFER POINTERS FROM CUDA HANDLES
  //

  ::thrust::device_ptr<double> pd_vertex_data =
      ::thrust::device_pointer_cast(reinterpret_cast<double*>(cuda_handles.verts.handle));
  ::thrust::device_ptr<uint32_t> pd_line_draw_data = ::thrust::device_pointer_cast(
      reinterpret_cast<uint32_t*>(cuda_handles.lineDrawStruct.handle));
  ::thrust::device_ptr<int8_t> pd_per_row_data = ::thrust::device_pointer_cast(
      reinterpret_cast<int8_t*>(cuda_handles.perRowData.handle));

  //
  // SELECT TRANSFORM FUNCTION
  //

  // which one to use?
  TransformFunctionPtr h_transform_function_ptr = nullptr;
  switch (transform_mode) {
    case TransformMode::kPassThrough:
      // leave function pointer null
      break;
    case TransformMode::kLonLatToMercator:
      cudaMemcpyFromSymbol(&h_transform_function_ptr, LonLatToMercator, sizeof(void*));
      break;
    default:
      throw std::runtime_error("In-Situ Line Data Conversion has invalid Transform Mode");
  }

  //
  // COPY AND TRANSFORM VERTEX DATA
  //

  // we can now allocate the final renderable vertex buffer
  // now that we know the total num verts
  // then run a functor to copy in the vertex and bounds data
  // we also pass each coordinate through a transform function

  ::thrust::for_each(
      ::thrust::make_zip_iterator(
          ::thrust::make_tuple(d_valid_row_indices.begin(),
                               d_first_vert_per_valid_row.begin(),
                               d_num_verts_per_valid_row.begin())),
      ::thrust::make_zip_iterator(::thrust::make_tuple(d_valid_row_indices.end(),
                                                       d_first_vert_per_valid_row.end(),
                                                       d_num_verts_per_valid_row.end())),
      CopyAndTransformVertexDataFunctor(
          ::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
          query_output_buffer_stride,
          coords_ptr_buffer_col_idx,
          ::thrust::raw_pointer_cast(pd_vertex_data),
          h_transform_function_ptr,
          coords_encoding));

  //
  // BUILD INDIRECT DRAW DATA
  //

  uint32_t row_count = d_valid_row_indices.size();

  ::thrust::counting_iterator<uint32_t> output_row_index_it1(0);
  ::thrust::for_each(
      ::thrust::make_zip_iterator(
          ::thrust::make_tuple(output_row_index_it1,
                               d_first_vert_per_valid_row.begin(),
                               d_num_verts_per_valid_row.begin())),
      ::thrust::make_zip_iterator(::thrust::make_tuple(output_row_index_it1 + row_count,
                                                       d_first_vert_per_valid_row.end(),
                                                       d_num_verts_per_valid_row.end())),
      BuildDrawDataFunctor(::thrust::raw_pointer_cast(pd_line_draw_data)));

  //
  // BUILD PER-ROW DATA
  //

  uint32_t per_row_data_buffer_num_cols = per_row_data_buffer_col_idxs.size();
  ::thrust::device_vector<uint32_t> d_per_row_data_buffer_col_idxs =
      per_row_data_buffer_col_idxs;
  ::thrust::device_vector<uint32_t> d_per_row_data_buffer_col_offsets =
      per_row_data_buffer_col_offsets;
  ::thrust::device_vector<uint32_t> d_per_row_data_buffer_col_types(
      per_row_data_buffer_num_cols);
  for (uint32_t i = 0; i < per_row_data_buffer_num_cols; i++) {
    d_per_row_data_buffer_col_types[i] = (uint32_t)per_row_data_buffer_col_types[i];
  }

  ::thrust::counting_iterator<uint32_t> output_row_index_it2(0);
  ::thrust::for_each(
      ::thrust::make_zip_iterator(
          ::thrust::make_tuple(d_valid_row_indices.begin(), output_row_index_it2)),
      ::thrust::make_zip_iterator(::thrust::make_tuple(d_valid_row_indices.end(),
                                                       output_row_index_it2 + row_count)),
      BuildPerRowDataFunctor(
          ::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
          query_output_buffer_stride,
          ::thrust::raw_pointer_cast(pd_per_row_data),
          per_row_data_buffer_stride,
          per_row_data_buffer_num_cols,
          ::thrust::raw_pointer_cast(&d_per_row_data_buffer_col_idxs[0]),
          ::thrust::raw_pointer_cast(&d_per_row_data_buffer_col_offsets[0]),
          ::thrust::raw_pointer_cast(&d_per_row_data_buffer_col_types[0])));

  //
  // FREE UP DEVICE MEMORY
  //

  d_valid_row_indices.clear();
  d_num_verts_per_valid_row.clear();
  d_num_lines_per_valid_row.clear();
  d_first_vert_per_valid_row.clear();
  d_first_line_per_valid_row.clear();
}

}  // namespace thrust
}  // namespace Rendering
}  // namespace QueryEngine
