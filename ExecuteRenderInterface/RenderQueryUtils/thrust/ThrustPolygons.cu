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

#include "ExecuteRenderInterface/RenderQueryUtils/thrust/ThrustPolygons.h"

#include <limits>

#include <thrust/binary_search.h>
#include <thrust/copy.h>
#include <thrust/execution_policy.h>
#include <thrust/fill.h>
#include <thrust/functional.h>
#include <thrust/iterator/constant_iterator.h>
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

constexpr double kRingSeparatorSentinelValue = -std::numeric_limits<double>::max();

struct GetRenderGroupFunctor {
  int8_t* _query_output_buffer_base_ptr;
  uint32_t _query_output_buffer_stride;
  uint32_t _render_group_idx;

  GetRenderGroupFunctor(int8_t* query_output_buffer_base_ptr,
                        uint32_t query_output_buffer_stride,
                        uint32_t render_group_idx)
      : _query_output_buffer_base_ptr(query_output_buffer_base_ptr)
      , _query_output_buffer_stride(query_output_buffer_stride)
      , _render_group_idx(render_group_idx) {}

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

    // NOTE: with NULL poly geo, render group gets set to -1 on import. Casting -1 to a
    // uint32_t makes it UINT32_MAX, and therefore is determined to be an invalid row.
    // So this just works automatically with null geo.
    // TODO(croot): if we ever remove render groups (which we will likely do at somepoint
    // in 2020), we'll need to be careful here as we'll need to check the vertex data when
    // this is run for an insitu query. Null poly geo will have 1 polygon ring with only 1
    // vertex, with the x/y coordinate of that vertex being NULL_DOUBLE

    // render group
    uint32_t render_group;
    if (key != EMPTY_KEY_64) {
      // pull from the render_group column
      int64_t v = p_row_values[_render_group_idx];
      if (v < 0) {
        // invalid render group, sort to the end
        render_group = UINT32_MAX;
      } else {
        // valid
        render_group = (int32_t)v;
      }
    } else {
      // invalid key row, sort to the end
      render_group = UINT32_MAX;
    }

    // outputs
    ::thrust::get<1>(t) = render_group;
  }
};

template <typename T, bool IsInSitu>
struct PolyBufferAccessor {
  int8_t* _buffer_ptr;
  uint32_t _buffer_ptr_idx;
};

template <typename T>
struct PolyBufferAccessor<T, true> {
  int8_t* _buffer_ptr;
  uint32_t _buffer_ptr_idx;

  explicit PolyBufferAccessor(uint32_t buffer_ptr_idx)
      : _buffer_ptr(nullptr), _buffer_ptr_idx(buffer_ptr_idx) {}

  inline __host__ __device__ T* operator()(const int64_t* p_row_values) {
    return reinterpret_cast<T*>(p_row_values[_buffer_ptr_idx]);
  }
};

template <typename T>
struct PolyBufferAccessor<T, false> {
  int8_t* _buffer_ptr;
  uint32_t _buffer_ptr_idx;

  explicit PolyBufferAccessor(int8_t* buffer_ptr, uint32_t buffer_ptr_idx)
      : _buffer_ptr(buffer_ptr), _buffer_ptr_idx(buffer_ptr_idx) {}

  inline __host__ __device__ T* operator()(const int64_t* p_row_values) {
    return reinterpret_cast<T*>(_buffer_ptr + p_row_values[_buffer_ptr_idx]);
  }
};

template <bool IsInSitu>
struct GetNumVertsAndPolysFunctor {
  int8_t* _query_output_buffer_base_ptr;
  uint32_t _query_output_buffer_stride;
  PolyBufferAccessor<int32_t, IsInSitu> _ring_sizes_accessor;
  uint32_t _ring_sizes_num_idx;

  GetNumVertsAndPolysFunctor(int8_t* query_output_buffer_base_ptr,
                             uint32_t query_output_buffer_stride,
                             PolyBufferAccessor<int32_t, IsInSitu> ring_sizes_accessor)
      : _query_output_buffer_base_ptr(query_output_buffer_base_ptr)
      , _query_output_buffer_stride(query_output_buffer_stride)
      , _ring_sizes_accessor(std::move(ring_sizes_accessor))
      , _ring_sizes_num_idx(_ring_sizes_accessor._buffer_ptr_idx + 1) {}

  template <typename Tuple>
  __host__ __device__ void operator()(Tuple t) {
    // inputs
    uint32_t sorted_row_index = ::thrust::get<0>(t);

    // compute total number of verts for this row
    uint32_t vert_count = 0;

    // row base
    int8_t* p_row_bytes =
        _query_output_buffer_base_ptr + (sorted_row_index * _query_output_buffer_stride);
    int64_t* p_row_values = reinterpret_cast<int64_t*>(p_row_bytes);

    // ring sizes ptr
    // buffer 64-bit value is the ptr
    // source values are int32_t so cast the ptr to that
    int32_t* p_ring_sizes = _ring_sizes_accessor(p_row_values);

    // ring sizes num
    // buffer 64-bit value can be cast down to uint32_t
    uint32_t num_ring_sizes = (uint32_t)p_row_values[_ring_sizes_num_idx];

    // verts per ring
    for (uint32_t i = 0; i < num_ring_sizes; i++) {
      vert_count += p_ring_sizes[i];
    }

    // repeats (3 per ring)
    // separators (between each ring, but not at the end)
    // bounds
    if (num_ring_sizes > 0) {
      vert_count += (num_ring_sizes * 4) + 3;
    }

    // outputs
    ::thrust::get<1>(t) = vert_count;
    ::thrust::get<2>(t) = num_ring_sizes;
  }
};

template <bool IsInSitu, bool BoundsIsInSitu = IsInSitu>
struct CopyAndTransformVertexAndBoundsDataFunctor {
  int8_t* _query_output_buffer_base_ptr;
  uint32_t _query_output_buffer_stride;
  PolyBufferAccessor<double, IsInSitu> _coords_accessor;
  PolyBufferAccessor<int32_t, IsInSitu> _rings_accessor;
  uint32_t _ring_sizes_num_idx;
  PolyBufferAccessor<double, BoundsIsInSitu> _bounds_accessor;
  EncodingType _coords_encoding;
  double* _pd_vertex_data;
  TransformFunctionPtr _transform_function_ptr;

  CopyAndTransformVertexAndBoundsDataFunctor(
      int8_t* query_output_buffer_base_ptr,
      uint32_t query_output_buffer_stride,
      PolyBufferAccessor<double, IsInSitu> coords_accessor,
      PolyBufferAccessor<int32_t, IsInSitu> rings_accessor,
      PolyBufferAccessor<double, BoundsIsInSitu> bounds_accessor,
      double* pd_vertex_data,
      TransformFunctionPtr transform_function_ptr,
      EncodingType coords_encoding)
      : _query_output_buffer_base_ptr(query_output_buffer_base_ptr)
      , _query_output_buffer_stride(query_output_buffer_stride)
      , _coords_accessor(std::move(coords_accessor))
      , _rings_accessor(std::move(rings_accessor))
      , _ring_sizes_num_idx(_rings_accessor._buffer_ptr_idx + 1)
      , _bounds_accessor(std::move(bounds_accessor))
      , _coords_encoding(coords_encoding)
      , _pd_vertex_data(pd_vertex_data)
      , _transform_function_ptr(transform_function_ptr) {}

  template <typename Tuple>
  __host__ __device__ void operator()(Tuple t) {
    // inputs
    uint32_t sorted_row_index = ::thrust::get<0>(t);
    uint32_t this_first_vert_per_row = ::thrust::get<1>(t);

    // row base
    int8_t* p_row_bytes =
        _query_output_buffer_base_ptr + (sorted_row_index * _query_output_buffer_stride);
    int64_t* p_row_values = reinterpret_cast<int64_t*>(p_row_bytes);

    // coords ptr
    // buffer 64-bit value is the ptr
    // source values are double/int32_t so cast the ptr to that
    double* p_coords_uncompressed = _coords_accessor(p_row_values);
    auto p_coords_compressed = reinterpret_cast<int32_t*>(p_coords_uncompressed);

    // bounds ptr
    // buffer 64-bit value is the ptr
    // source values are double so cast the ptr to that
    double* p_bounds = _bounds_accessor(p_row_values);

    // ring sizes ptr
    // buffer 64-bit value is the ptr
    // source values are int32_t so cast the ptr to that
    int32_t* p_ring_sizes = _rings_accessor(p_row_values);

    // ring sizes num
    // buffer 64-bit value can be cast down to uint32_t
    uint32_t num_ring_sizes = (uint32_t)p_row_values[_ring_sizes_num_idx];

    // empty?
    if (num_ring_sizes == 0) {
      return;
    }

    // copy coords and bounds to verts
    uint32_t vertex_data_idx = this_first_vert_per_row * 2;
    uint32_t coords_ring_start = 0;
    uint32_t coords_ring_idx = 0;

    auto copy_vert_compressed =
        [this, p_coords_compressed, &coords_ring_idx, &vertex_data_idx]() {
          int32_t xc = p_coords_compressed[coords_ring_idx++];
          int32_t yc = p_coords_compressed[coords_ring_idx++];
          double x = (180.0 / double(INT32_MAX)) * double(xc);
          double y = (90.0 / double(INT32_MAX)) * double(yc);
          if (_transform_function_ptr)
            _transform_function_ptr(x, y);
          _pd_vertex_data[vertex_data_idx++] = x;
          _pd_vertex_data[vertex_data_idx++] = y;
        };

    auto copy_vert_uncompressed =
        [this, p_coords_uncompressed, &coords_ring_idx, &vertex_data_idx]() {
          double x = p_coords_uncompressed[coords_ring_idx++];
          double y = p_coords_uncompressed[coords_ring_idx++];
          if (_transform_function_ptr)
            _transform_function_ptr(x, y);
          _pd_vertex_data[vertex_data_idx++] = x;
          _pd_vertex_data[vertex_data_idx++] = y;
        };

    auto copy_rings = [this,
                       p_ring_sizes,
                       num_ring_sizes,
                       &coords_ring_idx,
                       &coords_ring_start,
                       &vertex_data_idx](auto copy_vert_functor) {
      uint32_t last_ring = num_ring_sizes - 1;
      for (uint32_t i = 0; i < num_ring_sizes; i++) {
        // ring vertices
        coords_ring_idx = coords_ring_start;
        for (int32_t j = 0; j < p_ring_sizes[i]; j++) {
          copy_vert_functor();
        }

        // repeats
        coords_ring_idx = coords_ring_start;
        for (uint32_t j = 0; j < 3; j++) {
          copy_vert_functor();
        }

        // separator (between rings only)
        if (i < last_ring) {
          _pd_vertex_data[vertex_data_idx++] = kRingSeparatorSentinelValue;
          _pd_vertex_data[vertex_data_idx++] = kRingSeparatorSentinelValue;
        }

        // next ring
        coords_ring_start += p_ring_sizes[i] * 2;
      }
    };

    // copy rings
    if (_coords_encoding == kENCODING_GEOINT) {
      copy_rings(copy_vert_compressed);
    } else {
      copy_rings(copy_vert_uncompressed);
    }

    // bounds (uncompressed)
    double min_x = p_bounds[0];
    double min_y = p_bounds[1];
    double max_x = p_bounds[2];
    double max_y = p_bounds[3];
    _pd_vertex_data[vertex_data_idx++] = min_x;  // LL
    _pd_vertex_data[vertex_data_idx++] = min_y;
    _pd_vertex_data[vertex_data_idx++] = min_x;  // UL
    _pd_vertex_data[vertex_data_idx++] = max_y;
    _pd_vertex_data[vertex_data_idx++] = max_x;  // UR
    _pd_vertex_data[vertex_data_idx++] = max_y;
    _pd_vertex_data[vertex_data_idx++] = max_x;  // LR
    _pd_vertex_data[vertex_data_idx++] = min_y;
  }
};

template <bool IsInSitu>
struct BuildDrawDataFunctor {
  int8_t* _query_output_buffer_base_ptr;
  uint32_t _query_output_buffer_stride;
  PolyBufferAccessor<int32_t, IsInSitu> _rings_accessor;
  uint32_t _ring_sizes_num_idx;
  uint32_t* _pd_line_draw_data;
  uint32_t* _pd_poly_draw_data;
  uint32_t* _pd_bounds_draw_data;

  BuildDrawDataFunctor(int8_t* query_output_buffer_base_ptr,
                       uint32_t query_output_buffer_stride,
                       PolyBufferAccessor<int32_t, IsInSitu> rings_accessor,
                       uint32_t* pd_line_draw_data,
                       uint32_t* pd_poly_draw_data,
                       uint32_t* pd_bounds_draw_data)
      : _query_output_buffer_base_ptr(query_output_buffer_base_ptr)
      , _query_output_buffer_stride(query_output_buffer_stride)
      , _rings_accessor(std::move(rings_accessor))
      , _ring_sizes_num_idx(_rings_accessor._buffer_ptr_idx + 1)
      , _pd_line_draw_data(pd_line_draw_data)
      , _pd_poly_draw_data(pd_poly_draw_data)
      , _pd_bounds_draw_data(pd_bounds_draw_data) {}

  template <typename Tuple>
  __host__ __device__ void operator()(Tuple t) {
    // inputs
    uint32_t sorted_row_index = ::thrust::get<0>(t);
    uint32_t output_index = ::thrust::get<1>(t);
    uint32_t this_first_poly_per_row = ::thrust::get<2>(t);
    uint32_t this_first_vert_per_row = ::thrust::get<3>(t);
    uint32_t this_num_verts_per_row = ::thrust::get<4>(t);

    // row base
    int8_t* p_row_bytes =
        _query_output_buffer_base_ptr + (sorted_row_index * _query_output_buffer_stride);
    int64_t* p_row_values = reinterpret_cast<int64_t*>(p_row_bytes);

    // ring sizes ptr
    // buffer 64-bit value is the ptr
    // source values are int32_t so cast the ptr to that
    int32_t* p_ring_sizes = _rings_accessor(p_row_values);

    // ring sizes num
    // buffer 64-bit value can be cast down to uint32_t
    uint32_t num_ring_sizes = (uint32_t)p_row_values[_ring_sizes_num_idx];

    // indirect draw struct start indices
    uint32_t line_index = output_index * 4;
    uint32_t poly_index = this_first_poly_per_row * 4;
    uint32_t bounds_index = line_index;

    // typedef  struct {
    //    uint  count;
    //    uint  instanceCount;
    //    uint  first;
    //    uint  baseInstance;
    // } DrawArraysIndirectCommand;

    if (num_ring_sizes > 0) {
      // line draw data (all but the last four verts, including repeats and separators)
      _pd_line_draw_data[line_index++] = this_num_verts_per_row - 4;
      _pd_line_draw_data[line_index++] = 1;
      _pd_line_draw_data[line_index++] = this_first_vert_per_row;
      _pd_line_draw_data[line_index++] = 0;

      // bounds draw data (the last four verts)
      _pd_bounds_draw_data[bounds_index++] = 4;
      _pd_bounds_draw_data[bounds_index++] = 1;
      _pd_bounds_draw_data[bounds_index++] =
          this_first_vert_per_row + this_num_verts_per_row - 4;
      _pd_bounds_draw_data[bounds_index++] = 0;
    } else {
      // empty line draw data
      _pd_line_draw_data[line_index++] = 0;
      _pd_line_draw_data[line_index++] = 0;
      _pd_line_draw_data[line_index++] = 0;
      _pd_line_draw_data[line_index++] = 0;

      // empty bounds draw data
      _pd_bounds_draw_data[bounds_index++] = 0;
      _pd_bounds_draw_data[bounds_index++] = 0;
      _pd_bounds_draw_data[bounds_index++] = 0;
      _pd_bounds_draw_data[bounds_index++] = 0;
    }

    // poly draw data (all verts for each ring, skipping repeats and separators)
    for (uint32_t i = 0; i < num_ring_sizes; i++) {
      _pd_poly_draw_data[poly_index++] = p_ring_sizes[i];
      _pd_poly_draw_data[poly_index++] = 1;
      _pd_poly_draw_data[poly_index++] = this_first_vert_per_row;
      _pd_poly_draw_data[poly_index++] = 0;
      this_first_vert_per_row += (p_ring_sizes[i] + 4);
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
    // inputs
    uint32_t output_index = ::thrust::get<0>(t);
    uint32_t row_index = ::thrust::get<1>(t);

    // row base
    int8_t* p_row_bytes =
        _query_output_buffer_base_ptr + (row_index * _query_output_buffer_stride);
    int64_t* p_row_values = reinterpret_cast<int64_t*>(p_row_bytes);

    // output base
    int8_t* p_output_bytes = _pd_per_row_data + (output_index * _per_row_buffer_stride);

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
    ss << "In-Situ Polys Thrust Memory Error in " << stage_name << ": " << e.what()
       << " (row count = " << row_count << ")";
    throw gfx::OutOfGpuMemoryError(ss.str());
  } catch (::thrust::system_error& e) {
    if (fail_lambda) {
      fail_lambda();
    }
    std::stringstream ss;
    ss << "In-Situ Polys Thrust System Error in " << stage_name << ": " << e.what()
       << " (row count = " << row_count << ")";
    throw std::runtime_error(ss.str());
  }
}

}  // end namespace

struct PolygonDataConverter::InternalThrustState {
  __host__ InternalThrustState(DataMgrThrustContext& thrust_context)
      : d_sorted_row_index(make_device_vector_from_context<uint32_t>(thrust_context))
      , d_render_groups(make_device_vector_from_context<uint32_t>(thrust_context))
      , d_num_verts_per_row(make_device_vector_from_context<uint32_t>(thrust_context))
      , d_num_polys_per_row(make_device_vector_from_context<uint32_t>(thrust_context))
      , d_first_vert_per_row(make_device_vector_from_context<uint32_t>(thrust_context))
      , d_first_poly_per_row(make_device_vector_from_context<uint32_t>(thrust_context)) {}

  void resizeAll(const size_t new_size) {
    d_sorted_row_index.resize(new_size);
    d_render_groups.resize(new_size);
    d_num_verts_per_row.resize(new_size);
    d_num_polys_per_row.resize(new_size);
    d_first_vert_per_row.resize(new_size);
    d_first_poly_per_row.resize(new_size);
  }

  void clearAll() {
    d_sorted_row_index.clear();
    d_render_groups.clear();
    d_num_verts_per_row.clear();
    d_num_polys_per_row.clear();
    d_first_vert_per_row.clear();
    d_first_poly_per_row.clear();
  }

  ThrustAllocatorDeviceVector<uint32_t> d_sorted_row_index;
  ThrustAllocatorDeviceVector<uint32_t> d_render_groups;
  ThrustAllocatorDeviceVector<uint32_t> d_num_verts_per_row;
  ThrustAllocatorDeviceVector<uint32_t> d_num_polys_per_row;
  ThrustAllocatorDeviceVector<uint32_t> d_first_vert_per_row;
  ThrustAllocatorDeviceVector<uint32_t> d_first_poly_per_row;
};

void PolygonDataConverter::InternalThrustStateDeleter::operator()(
    InternalThrustState* ptr) {
  delete ptr;
}

//
// MAIN CLASS
//

void PolygonDataConverter::ConvertStage1(uint32_t query_row_count,
                                         int8_t* query_output_buffer_base_ptr,
                                         uint32_t query_output_buffer_stride,
                                         uint32_t ring_sizes_ptr_buffer_col_idx,
                                         uint32_t render_group_buffer_col_idx,
                                         uint32_t& row_count,
                                         uint32_t& vert_count,
                                         uint32_t& poly_count,
                                         int8_t* rings_sizes_buffer_base_ptr) {
  if (!state_) {
    state_ = std::unique_ptr<InternalThrustState, InternalThrustStateDeleter>(
        new InternalThrustState(thrust_context_), InternalThrustStateDeleter());
  }

  auto clean_up_on_error = [&] {
    row_count = 0;
    vert_count = 0;
    poly_count = 0;
  };

  clean_up_on_error();

  //
  // SIZE THESE
  //

  auto resize_query_row_count = [&] {
    state_->d_sorted_row_index.resize(query_row_count);
    state_->d_render_groups.resize(query_row_count);
  };

  run_thrust_stage_checked("resize query row count",
                           resize_query_row_count,
                           clean_up_on_error,
                           query_row_count);

  //
  // GET RENDER GROUP PER ROW
  //

  auto get_render_group_per_row = [&] {
    ::thrust::counting_iterator<uint32_t> row_index_it(0);
    ::thrust::for_each(
        thrust_context_.device_policy,
        ::thrust::make_zip_iterator(
            ::thrust::make_tuple(row_index_it, state_->d_render_groups.begin())),
        ::thrust::make_zip_iterator(::thrust::make_tuple(row_index_it + query_row_count,
                                                         state_->d_render_groups.end())),
        GetRenderGroupFunctor(::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
                              query_output_buffer_stride,
                              render_group_buffer_col_idx));
  };

  run_thrust_stage_checked("get render group per row",
                           get_render_group_per_row,
                           clean_up_on_error,
                           query_row_count);

  //
  // CREATE INDEX ARRAY AND SORT BY RENDER GROUP
  //

  // this gives us the master output order
  // all the invalid rows will be sorted to the end

  auto create_index_array_and_sort_by_render_group = [&] {
    ::thrust::sequence(thrust_context_.device_policy,
                       state_->d_sorted_row_index.begin(),
                       state_->d_sorted_row_index.end());
    ::thrust::sort_by_key(thrust_context_.device_policy,
                          state_->d_render_groups.begin(),
                          state_->d_render_groups.end(),
                          state_->d_sorted_row_index.begin());
  };

  run_thrust_stage_checked("create index array and sort by render group",
                           create_index_array_and_sort_by_render_group,
                           clean_up_on_error,
                           query_row_count);

  //
  // TOTAL NUM RENDER GROUPS
  //

  // first we need to find the first invalid row by searching for the first instance of
  // the invalid render group value
  //
  // so the last value in the vector will be the last group
  // and hence the number of groups is this plus one

  auto get_row_count = [&] {
    auto firstInvalidRowIt = ::thrust::lower_bound(thrust_context_.device_policy,
                                                   state_->d_render_groups.begin(),
                                                   state_->d_render_groups.end(),
                                                   UINT32_MAX);
    row_count = firstInvalidRowIt - state_->d_render_groups.begin();
  };

  run_thrust_stage_checked(
      "get row count", get_row_count, clean_up_on_error, query_row_count);

  //
  // ANY NON-EMPTY ROWS?
  //

  if (row_count == 0) {
    vert_count = 0;
    poly_count = 0;
    // not an error
    return;
  }

  //
  // RESIZE THE INDEX AND RENDER GROUP ARRAYS (discard everything beyond row_count)
  // AND SIZE THE REST
  //

  auto resize_other_arrays = [&] { state_->resizeAll(row_count); };

  run_thrust_stage_checked(
      "resize other arrays", resize_other_arrays, clean_up_on_error, row_count);

  //
  // GET NUM VERTS AND POLYS PER ROW
  //

  // we use the sorted index

  auto get_num_verts_and_polys_per_row = [&] {
    auto start_itr = ::thrust::make_zip_iterator(
        ::thrust::make_tuple(state_->d_sorted_row_index.begin(),
                             state_->d_num_verts_per_row.begin(),
                             state_->d_num_polys_per_row.begin()));
    auto end_itr = ::thrust::make_zip_iterator(
        ::thrust::make_tuple(state_->d_sorted_row_index.end(),
                             state_->d_num_verts_per_row.end(),
                             state_->d_num_polys_per_row.end()));

    if (rings_sizes_buffer_base_ptr) {
      ::thrust::for_each(
          thrust_context_.device_policy,
          start_itr,
          end_itr,
          GetNumVertsAndPolysFunctor<false>(
              ::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
              query_output_buffer_stride,
              PolyBufferAccessor<int32_t, false>(rings_sizes_buffer_base_ptr,
                                                 ring_sizes_ptr_buffer_col_idx)));
    } else {
      ::thrust::for_each(
          thrust_context_.device_policy,
          start_itr,
          end_itr,
          GetNumVertsAndPolysFunctor<true>(
              ::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
              query_output_buffer_stride,
              PolyBufferAccessor<int32_t, true>(ring_sizes_ptr_buffer_col_idx)));
    }
  };

  run_thrust_stage_checked("get num verts and polys per row",
                           get_num_verts_and_polys_per_row,
                           clean_up_on_error,
                           row_count);

  //
  // COMPUTE FIRST VERTS AND POLYS PER ROW AND TOTAL VERTS AND POLYS
  //

  // the firsts will be in sorted order, which is what we want
  // we need an exclusive-scan in each case but this does not compute
  // the final total, so we have to add back on the num of the last row

  auto get_vert_count = [&] {
    ::thrust::exclusive_scan(thrust_context_.device_policy,
                             state_->d_num_verts_per_row.begin(),
                             state_->d_num_verts_per_row.end(),
                             state_->d_first_vert_per_row.begin());

    vert_count = state_->d_first_vert_per_row[row_count - 1] +
                 state_->d_num_verts_per_row[row_count - 1];
  };

  run_thrust_stage_checked(
      "get vert count", get_vert_count, clean_up_on_error, row_count);

  auto get_poly_count = [&] {
    ::thrust::exclusive_scan(thrust_context_.device_policy,
                             state_->d_num_polys_per_row.begin(),
                             state_->d_num_polys_per_row.end(),
                             state_->d_first_poly_per_row.begin());

    poly_count = state_->d_first_poly_per_row[row_count - 1] +
                 state_->d_num_polys_per_row[row_count - 1];
  };

  run_thrust_stage_checked(
      "get poly count", get_poly_count, clean_up_on_error, row_count);
}

void PolygonDataConverter::ConvertStage2(
    uint32_t row_count,
    int8_t* query_output_buffer_base_ptr,
    uint32_t query_output_buffer_stride,
    uint32_t coords_ptr_buffer_col_idx,
    uint32_t ring_sizes_ptr_buffer_col_idx,
    uint32_t bounds_ptr_buffer_col_idx,
    const TransformMode transform_mode,
    const EncodingType coords_encoding,
    const std::vector<uint32_t> per_row_data_buffer_col_idxs,
    const std::vector<uint32_t> per_row_data_buffer_col_offsets,
    const std::vector<::gfx::BufferAttrType> per_row_data_buffer_col_types,
    uint32_t per_row_data_buffer_stride,
    const ::QueryRenderer::PolyInteropBufferHandles& cuda_handles,
    std::vector<uint32_t>& active_render_groups,
    std::vector<uint32_t>& num_rows_per_active_render_group,
    std::vector<uint32_t>& num_polys_per_active_render_group,
    int8_t* bounds_buffer_base_ptr,
    int8_t* coords_buffer_base_ptr,
    int8_t* rings_buffer_base_ptr) {
  CHECK(state_ != nullptr);
  //
  // GET RAW BUFFER POINTERS FROM CUDA HANDLES
  //

  ::thrust::device_ptr<double> pd_vertex_data = ::thrust::device_pointer_cast(
      reinterpret_cast<double*>(cuda_handles.vbo_handle.handle));
  ::thrust::device_ptr<uint32_t> pd_line_draw_data = ::thrust::device_pointer_cast(
      reinterpret_cast<uint32_t*>(cuda_handles.line_indirect_vbo_handle.handle));
  ::thrust::device_ptr<uint32_t> pd_poly_draw_data = ::thrust::device_pointer_cast(
      reinterpret_cast<uint32_t*>(cuda_handles.poly_indirect_vbo_handle.handle));
  ::thrust::device_ptr<uint32_t> pd_bounds_draw_data = ::thrust::device_pointer_cast(
      reinterpret_cast<uint32_t*>(cuda_handles.bounds_indirect_vbo_handle.handle));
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
      throw std::runtime_error("In-Situ Poly Data Conversion has invalid Transform Mode");
  }

  //
  // COPY AND TRANSFORM VERTEX DATA
  //

  // we can now allocate the final renderable vertex buffer
  // now that we know the total num verts
  // then run a functor to copy in the vertex and bounds data
  // we also pass each coordinate through a transform function

  auto copy_and_transform_vertex_data = [&] {
    auto start_copy_itr = ::thrust::make_zip_iterator(::thrust::make_tuple(
        state_->d_sorted_row_index.begin(), state_->d_first_vert_per_row.begin()));
    auto end_copy_itr = ::thrust::make_zip_iterator(::thrust::make_tuple(
        state_->d_sorted_row_index.end(), state_->d_first_vert_per_row.end()));
    if (coords_buffer_base_ptr) {
      ::thrust::for_each(thrust_context_.device_policy,
                         start_copy_itr,
                         end_copy_itr,
                         CopyAndTransformVertexAndBoundsDataFunctor<false>(
                             ::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
                             query_output_buffer_stride,
                             PolyBufferAccessor<double, false>(coords_buffer_base_ptr,
                                                               coords_ptr_buffer_col_idx),
                             PolyBufferAccessor<int32_t, false>(
                                 rings_buffer_base_ptr, ring_sizes_ptr_buffer_col_idx),
                             PolyBufferAccessor<double, false>(bounds_buffer_base_ptr,
                                                               bounds_ptr_buffer_col_idx),
                             ::thrust::raw_pointer_cast(pd_vertex_data),
                             h_transform_function_ptr,
                             coords_encoding));
    } else if (bounds_buffer_base_ptr) {
      ::thrust::for_each(
          thrust_context_.device_policy,
          start_copy_itr,
          end_copy_itr,
          CopyAndTransformVertexAndBoundsDataFunctor<true, false>(
              ::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
              query_output_buffer_stride,
              PolyBufferAccessor<double, true>(coords_ptr_buffer_col_idx),
              PolyBufferAccessor<int32_t, true>(ring_sizes_ptr_buffer_col_idx),
              PolyBufferAccessor<double, false>(bounds_buffer_base_ptr,
                                                bounds_ptr_buffer_col_idx),
              ::thrust::raw_pointer_cast(pd_vertex_data),
              h_transform_function_ptr,
              coords_encoding));
    } else {
      ::thrust::for_each(
          thrust_context_.device_policy,
          start_copy_itr,
          end_copy_itr,
          CopyAndTransformVertexAndBoundsDataFunctor<true>(
              ::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
              query_output_buffer_stride,
              PolyBufferAccessor<double, true>(coords_ptr_buffer_col_idx),
              PolyBufferAccessor<int32_t, true>(ring_sizes_ptr_buffer_col_idx),
              PolyBufferAccessor<double, true>(bounds_ptr_buffer_col_idx),
              ::thrust::raw_pointer_cast(pd_vertex_data),
              h_transform_function_ptr,
              coords_encoding));
    }
  };

  run_thrust_stage_checked("copy and transform vertex data",
                           copy_and_transform_vertex_data,
                           nullptr,
                           row_count);

  //
  // TOTAL NUM RENDER GROUPS
  //

  // d_render_groups array is now sorted by increasing value
  // so the last value in the vector will be the last group
  // and hence the number of groups is this plus one

  uint32_t num_render_groups = state_->d_render_groups[row_count - 1] + 1;

  //
  // ROWS AND POLYS PER RENDER GROUP
  //

  // now we know the number of render groups
  // we can allocate these final arrays
  // then we use the awesome reduce_by_key
  // to extract the total row and poly count
  // and index of the active render groups

  auto d_active_render_groups =
      make_device_vector_from_context<uint32_t>(thrust_context_);
  auto d_num_rows_per_active_render_group =
      make_device_vector_from_context<uint32_t>(thrust_context_);
  auto d_num_polys_per_active_render_group =
      make_device_vector_from_context<uint32_t>(thrust_context_);

  auto size_render_group_arrays = [&] {
    d_active_render_groups.resize(num_render_groups);
    d_num_rows_per_active_render_group.resize(num_render_groups);
    d_num_polys_per_active_render_group.resize(num_render_groups);
  };

  run_thrust_stage_checked(
      "size render group arrays", size_render_group_arrays, nullptr, row_count);

  uint32_t num_active_render_groups = 0;

  auto compute_active_render_groups = [&] {
    auto out_its_rows =
        ::thrust::reduce_by_key(thrust_context_.device_policy,
                                state_->d_render_groups.begin(),
                                state_->d_render_groups.end(),
                                ::thrust::make_constant_iterator<uint32_t>(1),
                                d_active_render_groups.begin(),
                                d_num_rows_per_active_render_group.begin());

    ::thrust::reduce_by_key(thrust_context_.device_policy,
                            state_->d_render_groups.begin(),
                            state_->d_render_groups.end(),
                            state_->d_num_polys_per_row.begin(),
                            d_active_render_groups.begin(),
                            d_num_polys_per_active_render_group.begin());

    num_active_render_groups = out_its_rows.first - d_active_render_groups.begin();
  };

  run_thrust_stage_checked(
      "compute active render groups", compute_active_render_groups, nullptr, row_count);

  //
  // BUILD INDIRECT DRAW DATA
  //

  auto build_indirect_draw_data = [&] {
    ::thrust::counting_iterator<uint32_t> output_index_it1(0);
    auto start_cnt_itr = ::thrust::make_zip_iterator(
        ::thrust::make_tuple(state_->d_sorted_row_index.begin(),
                             output_index_it1,
                             state_->d_first_poly_per_row.begin(),
                             state_->d_first_vert_per_row.begin(),
                             state_->d_num_verts_per_row.begin()));
    auto end_cnt_itr = ::thrust::make_zip_iterator(
        ::thrust::make_tuple(state_->d_sorted_row_index.end(),
                             output_index_it1 + row_count,
                             state_->d_first_poly_per_row.end(),
                             state_->d_first_vert_per_row.end(),
                             state_->d_num_verts_per_row.end()));

    if (rings_buffer_base_ptr) {
      ::thrust::for_each(thrust_context_.device_policy,
                         start_cnt_itr,
                         end_cnt_itr,
                         BuildDrawDataFunctor<false>(
                             ::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
                             query_output_buffer_stride,
                             PolyBufferAccessor<int32_t, false>(
                                 rings_buffer_base_ptr, ring_sizes_ptr_buffer_col_idx),
                             ::thrust::raw_pointer_cast(pd_line_draw_data),
                             ::thrust::raw_pointer_cast(pd_poly_draw_data),
                             ::thrust::raw_pointer_cast(pd_bounds_draw_data)));
    } else {
      ::thrust::for_each(
          thrust_context_.device_policy,
          start_cnt_itr,
          end_cnt_itr,
          BuildDrawDataFunctor<true>(
              ::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
              query_output_buffer_stride,
              PolyBufferAccessor<int32_t, true>(ring_sizes_ptr_buffer_col_idx),
              ::thrust::raw_pointer_cast(pd_line_draw_data),
              ::thrust::raw_pointer_cast(pd_poly_draw_data),
              ::thrust::raw_pointer_cast(pd_bounds_draw_data)));
    }
  };

  run_thrust_stage_checked(
      "build indirect draw data", build_indirect_draw_data, nullptr, row_count);

  //
  // BUILD PER-ROW DATA
  //

  auto d_per_row_data_buffer_col_idxs =
      make_device_vector_from_context<uint32_t>(thrust_context_);
  auto d_per_row_data_buffer_col_offsets =
      make_device_vector_from_context<uint32_t>(thrust_context_);
  auto d_per_row_data_buffer_col_types =
      make_device_vector_from_context<uint32_t>(thrust_context_);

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
    ::thrust::counting_iterator<uint32_t> output_index_it2(0);
    ::thrust::for_each(
        thrust_context_.device_policy,
        ::thrust::make_zip_iterator(
            ::thrust::make_tuple(output_index_it2, state_->d_sorted_row_index.begin())),
        ::thrust::make_zip_iterator(::thrust::make_tuple(
            output_index_it2 + row_count, state_->d_sorted_row_index.end())),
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
  // COPY HOST RESULTS BACK
  //

  auto resize_results = [&] {
    active_render_groups.resize(num_active_render_groups);
    num_rows_per_active_render_group.resize(num_active_render_groups);
    num_polys_per_active_render_group.resize(num_active_render_groups);
  };

  run_thrust_stage_checked("resize results", resize_results, nullptr, row_count);

  auto copy_back_results = [&] {
    ::thrust::copy_n(d_active_render_groups.begin(),
                     num_active_render_groups,
                     active_render_groups.begin());
    ::thrust::copy_n(d_num_rows_per_active_render_group.begin(),
                     num_active_render_groups,
                     num_rows_per_active_render_group.begin());
    ::thrust::copy_n(d_num_polys_per_active_render_group.begin(),
                     num_active_render_groups,
                     num_polys_per_active_render_group.begin());
  };

  run_thrust_stage_checked("copy back results", copy_back_results, nullptr, row_count);

  //
  // FREE UP DEVICE MEMORY
  //

  auto free_device_memory = [&] { state_->clearAll(); };

  run_thrust_stage_checked("free device memory", free_device_memory, nullptr, row_count);
}

}  // namespace QueryRenderer
