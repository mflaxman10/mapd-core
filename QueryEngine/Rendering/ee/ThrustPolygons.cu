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

#include "ThrustPolygons.h"

#include <QueryEngine/GpuRtConstants.h>

#include <thrust/transform.h>
#include <thrust/sequence.h>
#include <thrust/copy.h>
#include <thrust/fill.h>
#include <thrust/replace.h>
#include <thrust/functional.h>
#include <thrust/sort.h>
#include <thrust/scan.h>
#include <thrust/tuple.h>
#include <thrust/binary_search.h>
#include <thrust/iterator/zip_iterator.h>
#include <thrust/execution_policy.h>

#include <glog/logging.h>

#include <float.h> // for DBL_MAX

namespace QueryEngine {
namespace Rendering {
namespace thrust {

//
// TRANSFORMS
//

__host__ __device__
void LonLatToMercator(double& x, double& y) {
  // standard conversion from EPSG:4326 to EPSG:3857
  x = x * 111319.490778;
  y = 6378136.99911 * log(tan(0.00872664626 * y + 0.785398163397));
}

// device function pointers to the available transform functions
__device__ PolygonDataConverter::TransformFunctionPtr d_transform_function_ptr_lon_lat_to_mercator = LonLatToMercator;

//
// THRUST FUNCTORS
//

struct GetRenderGroupFunctor {
  
  int8_t* _query_output_buffer_base_ptr;
  uint32_t _query_output_buffer_stride;
  uint32_t _render_group_idx;

  GetRenderGroupFunctor(int8_t* query_output_buffer_base_ptr,
                        uint32_t query_output_buffer_stride,
                        uint32_t render_group_idx)
    : _query_output_buffer_base_ptr(query_output_buffer_base_ptr)
    , _query_output_buffer_stride(query_output_buffer_stride)
    , _render_group_idx(render_group_idx)
    {}
  
  template <typename Tuple> 
  __host__ __device__
  void operator()(Tuple t) {

    // inputs
    uint32_t row_index = ::thrust::get<0>(t);

    // row base
    int8_t* p_row_bytes = _query_output_buffer_base_ptr + (row_index * _query_output_buffer_stride);
    int64_t* p_row_values = reinterpret_cast<int64_t*>(p_row_bytes);

    // key (first value)
    int64_t key = *p_row_values;

    // render group
    uint32_t render_group;
    if (key != EMPTY_KEY_64) {
      // pull from the render_group column
      render_group = (uint32_t)p_row_values[_render_group_idx];
    } else {
      // force invalid rows to be sorted to the end
      render_group = UINT32_MAX;
    }

    // outputs
    ::thrust::get<1>(t) = render_group;
  }
};

struct GetNumVertsAndPolysFunctor {

  int8_t* _query_output_buffer_base_ptr;
  uint32_t _query_output_buffer_stride;
  uint32_t _ring_sizes_ptr_idx;
  uint32_t _ring_sizes_num_idx;

  GetNumVertsAndPolysFunctor(int8_t* query_output_buffer_base_ptr,
                             uint32_t query_output_buffer_stride,
                             uint32_t ring_sizes_ptr_idx)
    : _query_output_buffer_base_ptr(query_output_buffer_base_ptr)
    , _query_output_buffer_stride(query_output_buffer_stride)
    , _ring_sizes_ptr_idx(ring_sizes_ptr_idx)
    , _ring_sizes_num_idx(ring_sizes_ptr_idx + 1)
    {}

  template <typename Tuple>
  __host__ __device__
  void operator()(Tuple t) {

    // inputs
    uint32_t sorted_row_index = ::thrust::get<0>(t);

    // compute total number of verts for this row
    uint32_t vert_count = 0;

    // row base
    int8_t* p_row_bytes = _query_output_buffer_base_ptr + (sorted_row_index * _query_output_buffer_stride);
    int64_t* p_row_values = reinterpret_cast<int64_t*>(p_row_bytes);

    // ring sizes ptr
    // buffer 64-bit value is the ptr
    // source values are int32_t so cast the ptr to that
    int32_t* p_ring_sizes = reinterpret_cast<int32_t*>(p_row_values[_ring_sizes_ptr_idx]);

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
    vert_count += (num_ring_sizes * 4) + 3;

    // outputs
    ::thrust::get<1>(t) = vert_count;
    ::thrust::get<2>(t) = num_ring_sizes;
  }
};

struct CopyAndTransformVertexAndBoundsDataFunctor {
  
  int8_t* _query_output_buffer_base_ptr;
  uint32_t _query_output_buffer_stride;
  uint32_t _coords_ptr_idx;
  uint32_t _coords_num_idx;
  uint32_t _ring_sizes_ptr_idx;
  uint32_t _ring_sizes_num_idx;
  uint32_t _bounds_ptr_idx;
  uint32_t _bounds_num_idx;
  EncodingType _coords_encoding;

  double* _pd_vertex_data;

  PolygonDataConverter::TransformFunctionPtr _transform_function_ptr;
  
  CopyAndTransformVertexAndBoundsDataFunctor(int8_t* query_output_buffer_base_ptr,
                                             uint32_t query_output_buffer_stride,
                                             uint32_t coords_ptr_idx,
                                             uint32_t ring_sizes_ptr_idx,
                                             uint32_t bounds_ptr_idx,
                                             double* pd_vertex_data,
                                             PolygonDataConverter::TransformFunctionPtr transform_function_ptr,
                                             EncodingType coords_encoding)
    : _query_output_buffer_base_ptr(query_output_buffer_base_ptr)
    , _query_output_buffer_stride(query_output_buffer_stride)
    , _coords_ptr_idx(coords_ptr_idx)
    , _coords_num_idx(coords_ptr_idx + 1)
    , _ring_sizes_ptr_idx(ring_sizes_ptr_idx)
    , _ring_sizes_num_idx(ring_sizes_ptr_idx + 1)
    , _bounds_ptr_idx(bounds_ptr_idx)
    , _bounds_num_idx(bounds_ptr_idx + 1)
    , _pd_vertex_data(pd_vertex_data)
    , _transform_function_ptr(transform_function_ptr)
    , _coords_encoding(coords_encoding)
  {}
  
  template <typename Tuple> 
  __host__ __device__
  void operator()(Tuple t) {

    // inputs
    uint32_t sorted_row_index = ::thrust::get<0>(t);
    uint32_t this_first_vert_per_row = ::thrust::get<1>(t);

    // row base
    int8_t* p_row_bytes = _query_output_buffer_base_ptr + (sorted_row_index * _query_output_buffer_stride);
    int64_t* p_row_values = reinterpret_cast<int64_t*>(p_row_bytes);

    // coords ptr
    // buffer 64-bit value is the ptr
    // source values are double/int32_t so cast the ptr to that
    double* p_coords_uncompressed = reinterpret_cast<double*>(p_row_values[_coords_ptr_idx]);
    int32_t* p_coords_compressed = reinterpret_cast<int32_t*>(p_row_values[_coords_ptr_idx]);

    // bounds ptr
    // buffer 64-bit value is the ptr
    // source values are double so cast the ptr to that
    double* p_bounds = reinterpret_cast<double*>(p_row_values[_bounds_ptr_idx]);

    // ring sizes ptr
    // buffer 64-bit value is the ptr
    // source values are int32_t so cast the ptr to that
    int32_t* p_ring_sizes = reinterpret_cast<int32_t*>(p_row_values[_ring_sizes_ptr_idx]);

    // ring sizes num
    // buffer 64-bit value can be cast down to uint32_t
    uint32_t num_ring_sizes = (uint32_t)p_row_values[_ring_sizes_num_idx];

    // copy coords and bounds to verts
    uint32_t vertex_data_idx = this_first_vert_per_row * 2;
    uint32_t coords_ring_start = 0;

    // are we compressed or uncompressed?
    if (_coords_encoding == kENCODING_GEOINT) {
      // compressed coords
      uint32_t last_ring = num_ring_sizes - 1;
      for (uint32_t i = 0; i < num_ring_sizes; i++) {

        // ring vertices
        uint32_t k = coords_ring_start;
        for (uint32_t j = 0; j < p_ring_sizes[i]; j++) {
          int32_t xc = p_coords_compressed[k++];
          int32_t yc = p_coords_compressed[k++];
          double x = (180.0 / double(INT32_MAX)) * double(xc);
          double y = (90.0 / double(INT32_MAX)) * double(yc);
          if (_transform_function_ptr)
            _transform_function_ptr(x, y);
          _pd_vertex_data[vertex_data_idx++] = x;
          _pd_vertex_data[vertex_data_idx++] = y;
        }

        // repeats
        k = coords_ring_start;
        for (uint32_t j = 0; j < 3; j++) {
          int32_t xc = p_coords_compressed[k++];
          int32_t yc = p_coords_compressed[k++];
          double x = (180.0 / double(INT32_MAX)) * double(xc);
          double y = (90.0 / double(INT32_MAX)) * double(yc);
          if (_transform_function_ptr)
            _transform_function_ptr(x, y);
          _pd_vertex_data[vertex_data_idx++] = x;
          _pd_vertex_data[vertex_data_idx++] = y;
        }

        // separator (between rings only)
        if (i < last_ring) {
          _pd_vertex_data[vertex_data_idx++] = -DBL_MAX;
          _pd_vertex_data[vertex_data_idx++] = -DBL_MAX;
        }

        // next ring
        coords_ring_start += p_ring_sizes[i] * 2;
      }
    } else {
      // uncompressed coords
      uint32_t last_ring = num_ring_sizes - 1;
      for (uint32_t i = 0; i < num_ring_sizes; i++) {

        // ring vertices
        uint32_t k = coords_ring_start;
        for (uint32_t j = 0; j < p_ring_sizes[i]; j++) {
          double x = p_coords_uncompressed[k++];
          double y = p_coords_uncompressed[k++];
          if (_transform_function_ptr)
            _transform_function_ptr(x, y);
          _pd_vertex_data[vertex_data_idx++] = x;
          _pd_vertex_data[vertex_data_idx++] = y;
        }

        // repeats
        k = coords_ring_start;
        for (uint32_t j = 0; j < 3; j++) {
          double x = p_coords_uncompressed[k++];
          double y = p_coords_uncompressed[k++];
          if (_transform_function_ptr)
            _transform_function_ptr(x, y);
          _pd_vertex_data[vertex_data_idx++] = x;
          _pd_vertex_data[vertex_data_idx++] = y;
        }

        // separator (between rings only)
        if (i < last_ring) {
          _pd_vertex_data[vertex_data_idx++] = -DBL_MAX;
          _pd_vertex_data[vertex_data_idx++] = -DBL_MAX;
        }

        // next ring
        coords_ring_start += p_ring_sizes[i] * 2;
      }
    }

    // bounds (uncompressed)
    double min_x = p_bounds[0];
    double min_y = p_bounds[1];
    double max_x = p_bounds[2];
    double max_y = p_bounds[3];
    _pd_vertex_data[vertex_data_idx++] = min_x; // LL
    _pd_vertex_data[vertex_data_idx++] = min_y;
    _pd_vertex_data[vertex_data_idx++] = min_x; // UL
    _pd_vertex_data[vertex_data_idx++] = max_y;
    _pd_vertex_data[vertex_data_idx++] = max_x; // UR
    _pd_vertex_data[vertex_data_idx++] = max_y;
    _pd_vertex_data[vertex_data_idx++] = max_x; // LR
    _pd_vertex_data[vertex_data_idx++] = min_y;
  }
};

struct BuildDrawDataFunctor {
  
  int8_t* _query_output_buffer_base_ptr;
  uint32_t _query_output_buffer_stride;
  uint32_t _ring_sizes_ptr_idx;
  uint32_t _ring_sizes_num_idx;
  uint32_t* _pd_line_draw_data;
  uint32_t* _pd_poly_draw_data;
  uint32_t* _pd_bounds_draw_data;
  
  BuildDrawDataFunctor(int8_t* query_output_buffer_base_ptr,
                       uint32_t query_output_buffer_stride,
                       uint32_t ring_sizes_ptr_idx,
                       uint32_t* pd_line_draw_data,
                       uint32_t* pd_poly_draw_data,
                       uint32_t* pd_bounds_draw_data)
    : _query_output_buffer_base_ptr(query_output_buffer_base_ptr)
    , _query_output_buffer_stride(query_output_buffer_stride)
    , _ring_sizes_ptr_idx(ring_sizes_ptr_idx)
    , _ring_sizes_num_idx(ring_sizes_ptr_idx + 1)
    , _pd_line_draw_data(pd_line_draw_data)
    , _pd_poly_draw_data(pd_poly_draw_data)
    , _pd_bounds_draw_data(pd_bounds_draw_data)
  {}
  
  template <typename Tuple> 
  __host__ __device__
  void operator()(Tuple t) {

    // inputs
    uint32_t sorted_row_index = ::thrust::get<0>(t);
    uint32_t output_index = ::thrust::get<1>(t);
    uint32_t this_first_poly_per_row = ::thrust::get<2>(t);
    uint32_t this_first_vert_per_row = ::thrust::get<3>(t);
    uint32_t this_num_verts_per_row = ::thrust::get<4>(t);

    // row base
    int8_t* p_row_bytes = _query_output_buffer_base_ptr + (sorted_row_index * _query_output_buffer_stride);
    int64_t* p_row_values = reinterpret_cast<int64_t*>(p_row_bytes);

    // ring sizes ptr
    // buffer 64-bit value is the ptr
    // source values are int32_t so cast the ptr to that
    int32_t* p_ring_sizes = reinterpret_cast<int32_t*>(p_row_values[_ring_sizes_ptr_idx]);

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

    // line draw data (all but the last four verts, including repeats and separators)
    _pd_line_draw_data[line_index++] = this_num_verts_per_row - 4;
    _pd_line_draw_data[line_index++] = 1;
    _pd_line_draw_data[line_index++] = this_first_vert_per_row;
    _pd_line_draw_data[line_index++] = 0;

    // bounds draw data (the last four verts)
    _pd_bounds_draw_data[bounds_index++] = 4;
    _pd_bounds_draw_data[bounds_index++] = 1;
    _pd_bounds_draw_data[bounds_index++] = this_first_vert_per_row + this_num_verts_per_row - 4;
    _pd_bounds_draw_data[bounds_index++] = 0;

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
    , _pd_per_row_buffer_col_types(pd_per_row_buffer_col_types)
  {}

  template <typename Tuple>
  __host__ __device__
  void operator()(Tuple t) {

    // inputs
    uint32_t output_index = ::thrust::get<0>(t);
    uint32_t row_index = ::thrust::get<1>(t);

    // row base
    int8_t* p_row_bytes = _query_output_buffer_base_ptr + (row_index * _query_output_buffer_stride);
    int64_t* p_row_values = reinterpret_cast<int64_t*>(p_row_bytes);

    // output base
    int8_t* p_output_bytes = _pd_per_row_data + (output_index * _per_row_buffer_stride);

    // outputs
    // @TODO simon.eves
    // is there a more efficient implementation?
    // also need to implement the rowid/projection-query logic... how?
    for (uint32_t i = 0; i < _per_row_buffer_num_cols; i++) {
      switch (_pd_per_row_buffer_col_types[i]) {
      case (uint32_t)::Rendering::GL::Resources::GLBufferAttrType::INT: {
        // cast to int32
        int64_t* p_row_value_int64 = p_row_values + _pd_per_row_buffer_col_idxs[i];
        int32_t* p_output_int32 = reinterpret_cast<int32_t*>(p_output_bytes + _pd_per_row_buffer_col_offsets[i]);
        *p_output_int32 = (int32_t)(*p_row_value_int64);
        break;
      }
      case (uint32_t)::Rendering::GL::Resources::GLBufferAttrType::UINT: {
        // cast to uint32
        uint64_t* p_row_value_uint64 = reinterpret_cast<uint64_t*>(p_row_values + _pd_per_row_buffer_col_idxs[i]);
        uint32_t* p_output_uint32 = reinterpret_cast<uint32_t*>(p_output_bytes + _pd_per_row_buffer_col_offsets[i]);
        *p_output_uint32 = (uint32_t)(*p_row_value_uint64);
        break;
      }
      case (uint32_t)::Rendering::GL::Resources::GLBufferAttrType::INT64: {
        // copy int64
        int64_t* p_row_value_int64 = p_row_values + _pd_per_row_buffer_col_idxs[i];
        int64_t* p_output_int64 = reinterpret_cast<int64_t*>(p_output_bytes + _pd_per_row_buffer_col_offsets[i]);
        *p_output_int64 = *p_row_value_int64;
        break;
      }
      case (uint32_t)::Rendering::GL::Resources::GLBufferAttrType::UINT64: {
        // copy uint64
        uint64_t* p_row_value_uint64 = reinterpret_cast<uint64_t*>(p_row_values + _pd_per_row_buffer_col_idxs[i]);
        uint64_t* p_output_uint64 = reinterpret_cast<uint64_t*>(p_output_bytes + _pd_per_row_buffer_col_offsets[i]);
        *p_output_uint64 = *p_row_value_uint64;
        break;
      }
      case (uint32_t)::Rendering::GL::Resources::GLBufferAttrType::FLOAT: {
        // cast double to float
        double* p_row_value_double = reinterpret_cast<double*>(p_row_values + _pd_per_row_buffer_col_idxs[i]);
        float* p_output_float = reinterpret_cast<float*>(p_output_bytes + _pd_per_row_buffer_col_offsets[i]);
        *p_output_float = (float)(*p_row_value_double);
        break;
      }
      case (uint32_t)::Rendering::GL::Resources::GLBufferAttrType::DOUBLE: {
        // copy double
        double* p_row_value_double = reinterpret_cast<double*>(p_row_values + _pd_per_row_buffer_col_idxs[i]);
        double* p_output_double = reinterpret_cast<double*>(p_output_bytes + _pd_per_row_buffer_col_offsets[i]);
        *p_output_double = *p_row_value_double;
        break;
      }
      default:
        break;
      }
    }
  }
};

//
// MAIN CLASS
//

void
PolygonDataConverter::ConvertStage1(uint32_t query_row_count,
                                    int8_t* query_output_buffer_base_ptr,
                                    uint32_t query_output_buffer_stride,
                                    uint32_t ring_sizes_ptr_buffer_col_idx,
                                    uint32_t render_group_buffer_col_idx,
                                    uint32_t& row_count,
                                    uint32_t& vert_count,
                                    uint32_t& poly_count) {
  //
  // SIZE THESE
  //

  try {
    d_sorted_row_index.resize(query_row_count);
    d_render_groups.resize(query_row_count);
  } catch (...) {
    throw std::runtime_error("In-Situ Poly Data Conversion ran out of GPU memory");
  }

  //
  // GET RENDER GROUP PER ROW
  //

  ::thrust::counting_iterator<uint32_t> row_index_it(0);
  ::thrust::for_each(::thrust::make_zip_iterator(::thrust::make_tuple(row_index_it,
                                                                      d_render_groups.begin())),
                     ::thrust::make_zip_iterator(::thrust::make_tuple(row_index_it + query_row_count,
                                                                      d_render_groups.end())),
                     GetRenderGroupFunctor(::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
                                           query_output_buffer_stride,
                                           render_group_buffer_col_idx));

  //
  // CREATE INDEX ARRAY AND SORT BY RENDER GROUP
  //

  // this gives us the master output order
  // all the invalid rows will be sorted to the end

  ::thrust::sequence(d_sorted_row_index.begin(), d_sorted_row_index.end());
  ::thrust::sort_by_key(::thrust::device, d_render_groups.begin(), d_render_groups.end(), d_sorted_row_index.begin());

  //
  // TOTAL NUM RENDER GROUPS
  //

  // first we need to find the first invalid row by searching for the first instance of the invalid render group value
  //
  // so the last value in the vector will be the last group
  // and hence the number of groups is this plus one

  auto firstInvalidRowIt = ::thrust::lower_bound(::thrust::device, d_render_groups.begin(), d_render_groups.end(), UINT32_MAX);
  row_count = firstInvalidRowIt - d_render_groups.begin();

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

  try {
    d_sorted_row_index.resize(row_count);
    d_render_groups.resize(row_count);
    d_num_verts_per_row.resize(row_count);
    d_num_polys_per_row.resize(row_count);
    d_first_vert_per_row.resize(row_count);
    d_first_poly_per_row.resize(row_count);
  } catch (...) {
    throw std::runtime_error("In-Situ Poly Data Conversion ran out of GPU memory");
  }

  //
  // GET NUM VERTS AND POLYS PER ROW
  //

  // we use the sorted index

  ::thrust::for_each(::thrust::make_zip_iterator(::thrust::make_tuple(d_sorted_row_index.begin(),
                                                                      d_num_verts_per_row.begin(),
                                                                      d_num_polys_per_row.begin())),
                     ::thrust::make_zip_iterator(::thrust::make_tuple(d_sorted_row_index.end(),
                                                                      d_num_verts_per_row.end(),
                                                                      d_num_polys_per_row.end())),
                     GetNumVertsAndPolysFunctor(::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
                                                query_output_buffer_stride,
                                                ring_sizes_ptr_buffer_col_idx));

  //
  // COMPUTE FIRST VERTS AND POLYS PER ROW AND TOTAL VERTS AND POLYS
  //

  // the firsts will be in sorted order, which is what we want
  // we need an exclusive-scan in each case but this does not compute
  // the final total, so we have to add back on the num of the last row

  ::thrust::exclusive_scan(d_num_verts_per_row.begin(),
                           d_num_verts_per_row.end(),
                           d_first_vert_per_row.begin());

  vert_count = d_first_vert_per_row[row_count - 1] + d_num_verts_per_row[row_count - 1];

  ::thrust::exclusive_scan(d_num_polys_per_row.begin(),
                           d_num_polys_per_row.end(),
                           d_first_poly_per_row.begin());

  poly_count = d_first_poly_per_row[row_count - 1] + d_num_polys_per_row[row_count - 1];
}

void
PolygonDataConverter::ConvertStage2(uint32_t row_count,
                                    int8_t* query_output_buffer_base_ptr,
                                    uint32_t query_output_buffer_stride,
                                    uint32_t coords_ptr_buffer_col_idx,
                                    uint32_t ring_sizes_ptr_buffer_col_idx,
                                    uint32_t bounds_ptr_buffer_col_idx,
                                    const TransformMode transform_mode,
                                    const EncodingType coords_encoding,
                                    const std::vector<uint32_t> per_row_data_buffer_col_idxs,
                                    const std::vector<uint32_t> per_row_data_buffer_col_offsets,
                                    const std::vector<::Rendering::GL::Resources::GLBufferAttrType> per_row_data_buffer_col_types,
                                    uint32_t per_row_data_buffer_stride,
                                    const ::QueryRenderer::PolyCudaHandles& cuda_handles,
                                    std::vector<uint32_t>& active_render_groups,
                                    std::vector<uint32_t>& num_rows_per_active_render_group,
                                    std::vector<uint32_t>& num_polys_per_active_render_group) {
  //
  // GET RAW BUFFER POINTERS FROM CUDA HANDLES
  //

  ::thrust::device_ptr<double> pd_vertex_data = ::thrust::device_pointer_cast(reinterpret_cast<double*>(cuda_handles.verts.handle));
  ::thrust::device_ptr<uint32_t> pd_line_draw_data = ::thrust::device_pointer_cast(reinterpret_cast<uint32_t*>(cuda_handles.lineDrawStruct.handle));
  ::thrust::device_ptr<uint32_t> pd_poly_draw_data = ::thrust::device_pointer_cast(reinterpret_cast<uint32_t*>(cuda_handles.polyDrawStruct.handle));
  ::thrust::device_ptr<uint32_t> pd_bounds_draw_data = ::thrust::device_pointer_cast(reinterpret_cast<uint32_t*>(cuda_handles.boundsDrawStruct.handle));
  ::thrust::device_ptr<int8_t> pd_per_row_data = ::thrust::device_pointer_cast(reinterpret_cast<int8_t*>(cuda_handles.perRowData.handle));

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
    cudaMemcpyFromSymbol(&h_transform_function_ptr, d_transform_function_ptr_lon_lat_to_mercator, sizeof(void*));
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

  ::thrust::for_each(::thrust::make_zip_iterator(::thrust::make_tuple(d_sorted_row_index.begin(),
                                                                      d_first_vert_per_row.begin())),
                     ::thrust::make_zip_iterator(::thrust::make_tuple(d_sorted_row_index.end(),
                                                                      d_first_vert_per_row.end())),
                     CopyAndTransformVertexAndBoundsDataFunctor(::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
                                                                query_output_buffer_stride,
                                                                coords_ptr_buffer_col_idx,
                                                                ring_sizes_ptr_buffer_col_idx,
                                                                bounds_ptr_buffer_col_idx,
                                                                ::thrust::raw_pointer_cast(pd_vertex_data),
                                                                h_transform_function_ptr,
                                                                coords_encoding));

  //
  // TOTAL NUM RENDER GROUPS
  //

  // d_render_groups array is now sorted by increasing value
  // so the last value in the vector will be the last group
  // and hence the number of groups is this plus one

  uint32_t num_render_groups = d_render_groups[row_count - 1] + 1;

  //
  // ROWS AND POLYS PER RENDER GROUP
  //

  // now we know the number of render groups
  // we can allocate these final arrays
  // then we use the awesome reduce_by_key
  // to extract the total row and poly count
  // and index of the active render groups

  ::thrust::device_vector<uint32_t> d_active_render_groups;
  ::thrust::device_vector<uint32_t> d_num_rows_per_active_render_group;
  ::thrust::device_vector<uint32_t> d_num_polys_per_active_render_group;

  try {
    d_active_render_groups.resize(num_render_groups);
    d_num_rows_per_active_render_group.resize(num_render_groups);
    d_num_polys_per_active_render_group.resize(num_render_groups);
  } catch (...) {
    throw std::runtime_error("In-Situ Poly Data Conversion ran out of GPU memory");
  }

  auto out_its_rows = ::thrust::reduce_by_key(::thrust::device,
                                              d_render_groups.begin(), d_render_groups.end(),
                                              ::thrust::make_constant_iterator<uint32_t>(1),
                                              d_active_render_groups.begin(),
                                              d_num_rows_per_active_render_group.begin());

  ::thrust::reduce_by_key(::thrust::device,
                          d_render_groups.begin(), d_render_groups.end(),
                          d_num_polys_per_row.begin(),
                          d_active_render_groups.begin(),
                          d_num_polys_per_active_render_group.begin());

  uint32_t num_active_render_groups = out_its_rows.first - d_active_render_groups.begin();

  //
  // BUILD INDIRECT DRAW DATA
  //

  ::thrust::counting_iterator<uint32_t> output_index_it1(0);
  ::thrust::for_each(::thrust::make_zip_iterator(::thrust::make_tuple(d_sorted_row_index.begin(),
                                                                      output_index_it1,
                                                                      d_first_poly_per_row.begin(),
                                                                      d_first_vert_per_row.begin(),
                                                                      d_num_verts_per_row.begin())),
                     ::thrust::make_zip_iterator(::thrust::make_tuple(d_sorted_row_index.end(),
                                                                      output_index_it1 + row_count,
                                                                      d_first_poly_per_row.end(),
                                                                      d_first_vert_per_row.end(),
                                                                      d_num_verts_per_row.end())),
                     BuildDrawDataFunctor(::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
                                          query_output_buffer_stride,
                                          ring_sizes_ptr_buffer_col_idx,
                                          ::thrust::raw_pointer_cast(pd_line_draw_data),
                                          ::thrust::raw_pointer_cast(pd_poly_draw_data),
                                          ::thrust::raw_pointer_cast(pd_bounds_draw_data)));

  //
  // BUILD PER-ROW DATA
  //

  uint32_t per_row_data_buffer_num_cols = per_row_data_buffer_col_idxs.size();
  ::thrust::device_vector<uint32_t> d_per_row_data_buffer_col_idxs = per_row_data_buffer_col_idxs;
  ::thrust::device_vector<uint32_t> d_per_row_data_buffer_col_offsets = per_row_data_buffer_col_offsets;
  ::thrust::device_vector<uint32_t> d_per_row_data_buffer_col_types(per_row_data_buffer_num_cols);
  for (uint32_t i = 0; i < per_row_data_buffer_num_cols; i++) {
    d_per_row_data_buffer_col_types[i] = (uint32_t)per_row_data_buffer_col_types[i];
  }

  ::thrust::counting_iterator<uint32_t> output_index_it2(0);
  ::thrust::for_each(::thrust::make_zip_iterator(::thrust::make_tuple(output_index_it2,
                                                                      d_sorted_row_index.begin())),
                     ::thrust::make_zip_iterator(::thrust::make_tuple(output_index_it2 + row_count,
                                                                      d_sorted_row_index.end())),
                     BuildPerRowDataFunctor(::thrust::raw_pointer_cast(query_output_buffer_base_ptr),
                                            query_output_buffer_stride,
                                            ::thrust::raw_pointer_cast(pd_per_row_data),
                                            per_row_data_buffer_stride,
                                            per_row_data_buffer_num_cols,
                                            ::thrust::raw_pointer_cast(&d_per_row_data_buffer_col_idxs[0]),
                                            ::thrust::raw_pointer_cast(&d_per_row_data_buffer_col_offsets[0]),
                                            ::thrust::raw_pointer_cast(&d_per_row_data_buffer_col_types[0])));

  //
  // COPY HOST RESULTS BACK
  //

  active_render_groups.resize(num_active_render_groups);
  num_rows_per_active_render_group.resize(num_active_render_groups);
  num_polys_per_active_render_group.resize(num_active_render_groups);

  ::thrust::copy_n(d_active_render_groups.begin(), num_active_render_groups, active_render_groups.begin());
  ::thrust::copy_n(d_num_rows_per_active_render_group.begin(), num_active_render_groups, num_rows_per_active_render_group.begin());
  ::thrust::copy_n(d_num_polys_per_active_render_group.begin(), num_active_render_groups, num_polys_per_active_render_group.begin());

  //
  // FREE UP DEVICE MEMORY
  //

  d_sorted_row_index.clear();
  d_render_groups.clear();
  d_num_verts_per_row.clear();
  d_num_polys_per_row.clear();
  d_first_vert_per_row.clear();
  d_first_poly_per_row.clear();
}

} // namespace thrust
} // namespace Rendering
} // namespace QueryEngine
