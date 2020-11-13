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

#include "ExecuteRenderInterface/RenderQueryUtils/thrust/ThrustLines.h"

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
#include <thrust/system/system_error.h>
#include <thrust/transform.h>
#include <thrust/tuple.h>

#include "DataMgr/Allocators/thrust/TypedThrustAllocator.h"
#include "ExecuteRenderInterface/RenderQueryUtils/thrust/ThrustTransform.h"
#include "GfxDriver/RenderError.h"
#include "Logger/Logger.h"
#include "QueryEngine/GpuRtConstants.h"
#include "QueryRenderer/Utils/thrust/ThrustAllocatorDeviceVector.h"

namespace QueryRenderer {

using Data_Namespace::ThrustAllocatorDeviceVector;
using Data_Namespace::TypedThrustAllocator;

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

    // for NULL geo rows, where coords has just two
    // values which are the null sentinels, num_verts
    // will come out as 1, so the code below will already
    // tag the row as invalid due to insufficient points
    //
    // we should really check that the X and Y values are
    // the expected sentinels, but the result will be the
    // same so why bother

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
      , _coords_encoding(coords_encoding)
      , _pd_vertex_data(pd_vertex_data)
      , _transform_function_ptr(transform_function_ptr) {}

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
        case (uint32_t)::gfx::BufferAttrType::kInt: {
          // cast to int32
          int64_t* p_row_value_int64 = p_row_values + _pd_per_row_buffer_col_idxs[i];
          int32_t* p_output_int32 = reinterpret_cast<int32_t*>(
              p_output_bytes + _pd_per_row_buffer_col_offsets[i]);
          *p_output_int32 = (int32_t)(*p_row_value_int64);
          break;
        }
        case (uint32_t)::gfx::BufferAttrType::kUint: {
          // cast to uint32
          uint64_t* p_row_value_uint64 =
              reinterpret_cast<uint64_t*>(p_row_values + _pd_per_row_buffer_col_idxs[i]);
          uint32_t* p_output_uint32 = reinterpret_cast<uint32_t*>(
              p_output_bytes + _pd_per_row_buffer_col_offsets[i]);
          *p_output_uint32 = (uint32_t)(*p_row_value_uint64);
          break;
        }
        case (uint32_t)::gfx::BufferAttrType::kInt64: {
          // copy int64
          int64_t* p_row_value_int64 = p_row_values + _pd_per_row_buffer_col_idxs[i];
          int64_t* p_output_int64 = reinterpret_cast<int64_t*>(
              p_output_bytes + _pd_per_row_buffer_col_offsets[i]);
          *p_output_int64 = *p_row_value_int64;
          break;
        }
        case (uint32_t)::gfx::BufferAttrType::kUint64: {
          // copy uint64
          uint64_t* p_row_value_uint64 =
              reinterpret_cast<uint64_t*>(p_row_values + _pd_per_row_buffer_col_idxs[i]);
          uint64_t* p_output_uint64 = reinterpret_cast<uint64_t*>(
              p_output_bytes + _pd_per_row_buffer_col_offsets[i]);
          *p_output_uint64 = *p_row_value_uint64;
          break;
        }
        case (uint32_t)::gfx::BufferAttrType::kFloat: {
          // cast double to float
          double* p_row_value_double =
              reinterpret_cast<double*>(p_row_values + _pd_per_row_buffer_col_idxs[i]);
          float* p_output_float = reinterpret_cast<float*>(
              p_output_bytes + _pd_per_row_buffer_col_offsets[i]);
          *p_output_float = (float)(*p_row_value_double);
          break;
        }
        case (uint32_t)::gfx::BufferAttrType::kDouble: {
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

void run_thrust_stage_checked(const std::string& stage_name,
                              std::function<void()> run_lambda,
                              std::function<void()> fail_lambda,
                              uint32_t row_count) {
  try {
    run_lambda();
  } catch (std::bad_alloc& e) {
    if (fail_lambda) {
      fail_lambda();
    }
    std::stringstream ss;
    ss << "In-Situ Lines Thrust Memory Error in " << stage_name << ": " << e.what()
       << " (row count = " << row_count << ")";
    throw gfx::OutOfGpuMemoryError(ss.str());
  } catch (::thrust::system_error& e) {
    if (fail_lambda) {
      fail_lambda();
    }
    std::stringstream ss;
    ss << "In-Situ Lines Thrust Memory Error in " << stage_name << ": " << e.what()
       << " (row count = " << row_count << ")";
    throw std::runtime_error(ss.str());
  }
}

}  // namespace

//
// internal state class
//
struct LineDataConverter::InternalThrustState {
  InternalThrustState(DataMgrThrustContext& thrust_context)
      : d_valid_row_indices(make_device_vector_from_context<uint32_t>(thrust_context))
      , d_num_verts_per_valid_row(
            make_device_vector_from_context<uint32_t>(thrust_context))
      , d_num_lines_per_valid_row(
            make_device_vector_from_context<uint32_t>(thrust_context))
      , d_first_vert_per_valid_row(
            make_device_vector_from_context<uint32_t>(thrust_context))
      , d_first_line_per_valid_row(
            make_device_vector_from_context<uint32_t>(thrust_context)) {}

  void resizeAll(const size_t new_size) {
    d_valid_row_indices.resize(new_size);
    d_num_verts_per_valid_row.resize(new_size);
    d_num_lines_per_valid_row.resize(new_size);
    d_first_vert_per_valid_row.resize(new_size);
    d_first_line_per_valid_row.resize(new_size);
  }

  void clearAll() {
    d_valid_row_indices.clear();
    d_num_verts_per_valid_row.clear();
    d_num_lines_per_valid_row.clear();
    d_first_vert_per_valid_row.clear();
    d_first_line_per_valid_row.clear();
  }

  ThrustAllocatorDeviceVector<uint32_t> d_valid_row_indices;
  ThrustAllocatorDeviceVector<uint32_t> d_num_verts_per_valid_row;
  ThrustAllocatorDeviceVector<uint32_t> d_num_lines_per_valid_row;
  ThrustAllocatorDeviceVector<uint32_t> d_first_vert_per_valid_row;
  ThrustAllocatorDeviceVector<uint32_t> d_first_line_per_valid_row;
};

void LineDataConverter::InternalThrustStateDeleter::operator()(InternalThrustState* ptr) {
  delete ptr;
}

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
  if (!state_) {
    state_ = std::unique_ptr<InternalThrustState, InternalThrustStateDeleter>(
        new InternalThrustState(thrust_context_), InternalThrustStateDeleter());
  }

  // how many bits to shift to convert from num bytes to num verts
  // compressed is four bytes per value, eight bytes per vert, shift 3
  // uncompressed is eight bytes per value, sixteen bytes per vert, shift 4
  uint32_t coords_bytes_to_verts_shift = (coords_encoding == kENCODING_GEOINT) ? 3 : 4;

  auto clean_up_on_error = [&] {
    row_count = 0;
    vert_count = 0;
    line_count = 0;
  };

  clean_up_on_error();

  //
  // SIZE THIS
  //

  auto resize_valid_rows = [&] { state_->d_valid_row_indices.resize(query_row_count); };

  run_thrust_stage_checked(
      "resize valid rows", resize_valid_rows, clean_up_on_error, query_row_count);

  //
  // GET COMPACTED VALID ROW INDICES
  //

  auto get_compacted_valid_row_indices = [&] {
    // pull array of either valid or invalid indices
    ::thrust::counting_iterator<uint32_t> row_index_it(0);
    ::thrust::for_each(
        thrust_context_.device_policy,
        ::thrust::make_zip_iterator(
            ::thrust::make_tuple(row_index_it, state_->d_valid_row_indices.begin())),
        ::thrust::make_zip_iterator(::thrust::make_tuple(
            row_index_it + query_row_count, state_->d_valid_row_indices.end())),
        GetValidRowIndexFunctor(::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
                                query_output_buffer_stride,
                                coords_ptr_buffer_col_idx,
                                coords_bytes_to_verts_shift));
  };

  run_thrust_stage_checked("get compacted valid row indices",
                           get_compacted_valid_row_indices,
                           clean_up_on_error,
                           query_row_count);

  auto sort_row_indices = [&] {
    // sort (invalid sorted to the end)
    ::thrust::sort(thrust_context_.device_policy,
                   state_->d_valid_row_indices.begin(),
                   state_->d_valid_row_indices.end());
  };

  run_thrust_stage_checked(
      "sort row indices", sort_row_indices, clean_up_on_error, query_row_count);

  auto find_row_count = [&] {
    // valid count is index of first invalid
    auto firstInvalidRowIt = ::thrust::lower_bound(thrust_context_.device_policy,
                                                   state_->d_valid_row_indices.begin(),
                                                   state_->d_valid_row_indices.end(),
                                                   UINT32_MAX);
    row_count = firstInvalidRowIt - state_->d_valid_row_indices.begin();
  };

  run_thrust_stage_checked(
      "find row count", find_row_count, clean_up_on_error, query_row_count);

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

  auto resize_other_arrays = [&] { state_->resizeAll(row_count); };

  run_thrust_stage_checked(
      "resize other arrays", resize_other_arrays, clean_up_on_error, row_count);

  //
  // GET NUM VERTS AND LINES PER ROW
  //

  auto get_num_verts_and_lines_per_row = [&] {
    // run the functor
    ::thrust::for_each(thrust_context_.device_policy,
                       ::thrust::make_zip_iterator(::thrust::make_tuple(
                           state_->d_valid_row_indices.begin(),
                           state_->d_num_verts_per_valid_row.begin(),
                           state_->d_num_lines_per_valid_row.begin())),
                       ::thrust::make_zip_iterator(
                           ::thrust::make_tuple(state_->d_valid_row_indices.end(),
                                                state_->d_num_verts_per_valid_row.end(),
                                                state_->d_num_lines_per_valid_row.end())),
                       GetNumVertsAndLinesFunctor(
                           ::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
                           query_output_buffer_stride,
                           coords_ptr_buffer_col_idx,
                           coords_bytes_to_verts_shift));
  };

  run_thrust_stage_checked("get num verts and lines per row",
                           get_num_verts_and_lines_per_row,
                           clean_up_on_error,
                           row_count);

  //
  // COMPUTE FIRST VERTS AND LINES PER ROW AND TOTAL VERTS AND LINES
  //

  // the firsts will be in sorted order, which is what we want
  // we need an exclusive-scan in each case but this does not compute
  // the final total, so we have to add back on the num of the last row

  auto get_vert_count = [&] {
    ::thrust::exclusive_scan(thrust_context_.device_policy,
                             state_->d_num_verts_per_valid_row.begin(),
                             state_->d_num_verts_per_valid_row.end(),
                             state_->d_first_vert_per_valid_row.begin());

    vert_count = state_->d_first_vert_per_valid_row[row_count - 1] +
                 state_->d_num_verts_per_valid_row[row_count - 1];
  };

  run_thrust_stage_checked(
      "get vert count", get_vert_count, clean_up_on_error, row_count);

  auto get_line_count = [&] {
    ::thrust::exclusive_scan(thrust_context_.device_policy,
                             state_->d_num_lines_per_valid_row.begin(),
                             state_->d_num_lines_per_valid_row.end(),
                             state_->d_first_line_per_valid_row.begin());

    line_count = state_->d_first_line_per_valid_row[row_count - 1] +
                 state_->d_num_lines_per_valid_row[row_count - 1];
  };

  run_thrust_stage_checked(
      "get line count", get_line_count, clean_up_on_error, row_count);
}

void LineDataConverter::ConvertStage2(
    int8_t* query_output_buffer_base_ptr,
    uint32_t query_output_buffer_stride,
    uint32_t coords_ptr_buffer_col_idx,
    const TransformMode transform_mode,
    const EncodingType coords_encoding,
    const std::vector<uint32_t> per_row_data_buffer_col_idxs,
    const std::vector<uint32_t> per_row_data_buffer_col_offsets,
    const std::vector<::gfx::BufferAttrType> per_row_data_buffer_col_types,
    uint32_t per_row_data_buffer_stride,
    const ::QueryRenderer::LineInteropBufferHandles& cuda_handles) {
  CHECK(state_ != nullptr);
  //
  // GET RAW BUFFER POINTERS FROM CUDA HANDLES
  //

  ::thrust::device_ptr<double> pd_vertex_data = ::thrust::device_pointer_cast(
      reinterpret_cast<double*>(cuda_handles.vbo_handle.handle));
  ::thrust::device_ptr<uint32_t> pd_line_draw_data = ::thrust::device_pointer_cast(
      reinterpret_cast<uint32_t*>(cuda_handles.line_indirect_vbo_handle.handle));
  ::thrust::device_ptr<int8_t> pd_per_row_data = ::thrust::device_pointer_cast(
      reinterpret_cast<int8_t*>(cuda_handles.ssbo_handle.handle));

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
#ifdef HAVE_CUDA
      cudaMemcpyFromSymbol(&h_transform_function_ptr, LonLatToMercator, sizeof(void*));
#else
      h_transform_function_ptr = LonLatToMercator;
#endif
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

  uint32_t row_count = state_->d_valid_row_indices.size();

  auto copy_and_transform_vertex_data = [&] {
    ::thrust::for_each(thrust_context_.device_policy,
                       ::thrust::make_zip_iterator(::thrust::make_tuple(
                           state_->d_valid_row_indices.begin(),
                           state_->d_first_vert_per_valid_row.begin(),
                           state_->d_num_verts_per_valid_row.begin())),
                       ::thrust::make_zip_iterator(
                           ::thrust::make_tuple(state_->d_valid_row_indices.end(),
                                                state_->d_first_vert_per_valid_row.end(),
                                                state_->d_num_verts_per_valid_row.end())),
                       CopyAndTransformVertexDataFunctor(
                           ::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
                           query_output_buffer_stride,
                           coords_ptr_buffer_col_idx,
                           ::thrust::raw_pointer_cast(pd_vertex_data),
                           h_transform_function_ptr,
                           coords_encoding));
  };

  run_thrust_stage_checked("copy and transform vertex data",
                           copy_and_transform_vertex_data,
                           nullptr,
                           row_count);

  //
  // BUILD INDIRECT DRAW DATA
  //

  auto build_indirect_draw_data = [&] {
    ::thrust::counting_iterator<uint32_t> output_row_index_it1(0);
    ::thrust::for_each(
        thrust_context_.device_policy,
        ::thrust::make_zip_iterator(
            ::thrust::make_tuple(output_row_index_it1,
                                 state_->d_first_vert_per_valid_row.begin(),
                                 state_->d_num_verts_per_valid_row.begin())),
        ::thrust::make_zip_iterator(
            ::thrust::make_tuple(output_row_index_it1 + row_count,
                                 state_->d_first_vert_per_valid_row.end(),
                                 state_->d_num_verts_per_valid_row.end())),
        BuildDrawDataFunctor(::thrust::raw_pointer_cast(pd_line_draw_data)));
  };

  run_thrust_stage_checked(
      "build indirect draw data", build_indirect_draw_data, nullptr, row_count);

  //
  // BUILD PER-ROW DATA
  //

  auto d_per_row_data_buffer_col_idxs =
      QueryRenderer::make_device_vector_from_context<uint32_t>(thrust_context_);
  auto d_per_row_data_buffer_col_offsets =
      QueryRenderer::make_device_vector_from_context<uint32_t>(thrust_context_);
  auto d_per_row_data_buffer_col_types =
      QueryRenderer::make_device_vector_from_context<uint32_t>(thrust_context_);

  uint32_t per_row_data_buffer_num_cols = per_row_data_buffer_col_idxs.size();

  auto copy_per_row_data = [&] {
    d_per_row_data_buffer_col_idxs = per_row_data_buffer_col_idxs;
    d_per_row_data_buffer_col_offsets = per_row_data_buffer_col_offsets;
    d_per_row_data_buffer_col_types.resize(per_row_data_buffer_num_cols);
    for (uint32_t i = 0; i < per_row_data_buffer_num_cols; i++) {
      d_per_row_data_buffer_col_types[i] = (uint32_t)per_row_data_buffer_col_types[i];
    }
  };

  run_thrust_stage_checked("copy per-row data", copy_per_row_data, nullptr, row_count);

  auto build_per_row_data = [&] {
    ::thrust::counting_iterator<uint32_t> output_row_index_it2(0);
    ::thrust::for_each(
        thrust_context_.device_policy,
        ::thrust::make_zip_iterator(::thrust::make_tuple(
            state_->d_valid_row_indices.begin(), output_row_index_it2)),
        ::thrust::make_zip_iterator(::thrust::make_tuple(
            state_->d_valid_row_indices.end(), output_row_index_it2 + row_count)),
        BuildPerRowDataFunctor(
            ::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
            query_output_buffer_stride,
            ::thrust::raw_pointer_cast(pd_per_row_data),
            per_row_data_buffer_stride,
            per_row_data_buffer_num_cols,
            ::thrust::raw_pointer_cast(&d_per_row_data_buffer_col_idxs[0]),
            ::thrust::raw_pointer_cast(&d_per_row_data_buffer_col_offsets[0]),
            ::thrust::raw_pointer_cast(&d_per_row_data_buffer_col_types[0])));
  };

  run_thrust_stage_checked("build per-row data", build_per_row_data, nullptr, row_count);

  //
  // FREE UP DEVICE MEMORY
  //

  auto free_device_memory = [&] { state_->clearAll(); };

  run_thrust_stage_checked("free device memory", free_device_memory, nullptr, row_count);
}

}  // namespace QueryRenderer
