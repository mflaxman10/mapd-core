/*
 * Copyright 2022 HEAVY.AI, Inc.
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

#include "QueryEngine/TableFunctions/SystemFunctions/ee/OmniverseConnector.h"

#include <tbb/blocked_range.h>
#include <tbb/parallel_for.h>

#include <cassert>

#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

// local STB symbols in non-rendering build
// use STB symbols from GfxDriver in rendering build
#ifndef HAVE_RENDERING
#define STB_IMAGE_WRITE_IMPLEMENTATION
#endif
#include <ThirdParty/stb/stb_image_write.h>

#include <ThirdParty/poly2tri/poly2tri/poly2tri.h>

//
// namespace
//

namespace omniverse_connector {

//
// Helpers
//

namespace {

template <typename Type = std::chrono::steady_clock::time_point>
Type timer_start() {
  return std::chrono::steady_clock::now();
}

template <typename Type = std::chrono::steady_clock::time_point,
          typename TypeR = std::chrono::milliseconds>
typename TypeR::rep timer_stop(Type clock_begin) {
  auto duration =
      std::chrono::duration_cast<TypeR>(std::chrono::steady_clock::now() - clock_begin);
  return duration.count();
}

bool is_grid_size_valid(const int32_t grid_size_x,
                        const int32_t grid_size_y,
                        const int64_t num_points) {
  auto const grid_size =
      static_cast<int64_t>(grid_size_x) * static_cast<int64_t>(grid_size_y);
  if (num_points != grid_size) {
    std::cerr << "ERROR: grid_size/num_points mismatch (grid_size=" << grid_size
              << ", num_points=" << num_points << ")" << std::endl;
    return false;
  }
  return true;
}

struct WritePNGContext {
  int8_t* png_bytes = nullptr;
  int32_t num_png_bytes = 0;
};

void write_png_func(void* context, void* data, int size) {
  auto* write_png_context = static_cast<WritePNGContext*>(context);
  write_png_context->png_bytes = reinterpret_cast<int8_t*>(malloc(size));
  write_png_context->num_png_bytes = size;
  std::memcpy(write_png_context->png_bytes, data, size);
}

}  // namespace

////////////////////////////////////////////////////////////////////////////////////////////////
// EXPORT GRID MESH
////////////////////////////////////////////////////////////////////////////////////////////////

template <typename TXY, typename TZ>
int32_t* export_grid_mesh(const MeshType mesh_type,
                          const double tile_origin_x,
                          const double tile_origin_y,
                          const int32_t grid_size_x,
                          const int32_t grid_size_y,
                          const TXY x_min,
                          const TXY y_min,
                          const TXY x_scale_input_to_bin,
                          const TXY y_scale_input_to_bin,
                          const TXY* x,
                          const TXY* y,
                          const TZ* z,
                          const int64_t num_rows,
                          int32_t& mesh_data_size) {
  // can only generate mesh if the result set fully populates the grid
  if (!is_grid_size_valid(grid_size_x, grid_size_y, num_rows)) {
    std::cout << "ERROR: invalid grid size" << std::endl;
    mesh_data_size = 0;
    return nullptr;
  }

  // any points?
  if (num_rows == 0) {
    std::cout << "ERROR: invalid num_rows" << std::endl;
    mesh_data_size = 0;
    return nullptr;
  }

  // start timer
  auto total_timer = timer_start();

  // compute sizes
  auto const grid_size =
      static_cast<int64_t>(grid_size_x) * static_cast<int64_t>(grid_size_y);
  int32_t num_points{};
  int32_t num_indices{};
  int32_t num_faces{};
  if (mesh_type == MeshType::kInterpolated) {
    // triangles
    num_points = grid_size;
    num_faces = (grid_size_x - 1) * (grid_size_y - 1) * 2;
    num_indices = num_faces * 3;
  } else if (mesh_type == MeshType::kStepped) {
    // quads
    num_points = grid_size * 4;
    num_faces = ((grid_size_x * 3) + 1) * ((grid_size_y * 3) + 1);
    num_indices = num_faces * 4;
  }
  int32_t rowid_block_size = 2;
  int32_t points_block_size = 1 + (num_points * 3);
  int32_t indices_block_size = 1 + num_indices;
  int32_t face_vertex_counts_block_size = 2;
  int32_t extent_block_size = 6;
  int32_t world_position_block_size = 6;
  int32_t total_size = rowid_block_size + points_block_size + indices_block_size +
                       face_vertex_counts_block_size + extent_block_size +
                       world_position_block_size;

  std::cout << "DEBUG: export_grid_mesh_size:" << std::endl;
  std::cout << "DEBUG:   rowid_block_size              = " << rowid_block_size
            << std::endl;
  std::cout << "DEBUG:   points_block_size             = " << points_block_size
            << std::endl;
  std::cout << "DEBUG:   indices_block_size            = " << indices_block_size
            << std::endl;
  std::cout << "DEBUG:   face_vertex_counts_block_size = "
            << face_vertex_counts_block_size << std::endl;
  std::cout << "DEBUG:   extent_block_size             = " << extent_block_size
            << std::endl;
  std::cout << "DEBUG:   world_position_block_size     = " << world_position_block_size
            << std::endl;
  std::cout << "DEBUG:   TOTAL                         = " << total_size << std::endl;

  // malloc the persistent buffer
  int32_t* mesh_data = static_cast<int32_t*>(malloc(total_size * sizeof(int32_t)));
  if (!mesh_data) {
    std::cout << "ERROR: failed to allocate mesh_data buffer" << std::endl;
    return nullptr;
  }

  // prepare to populate mesh data
  int32_t* p_mesh_data = mesh_data;

  // add rowid (zero in this case)

  int64_t* p_rowid_data = reinterpret_cast<int64_t*>(p_mesh_data);

  *p_rowid_data = 0LL;

  p_mesh_data += 2;

  // add mesh

  if (num_points > 0) {
    if (mesh_type == MeshType::kInterpolated) {
      //
      // store the points count
      //

      *p_mesh_data++ = grid_size;

      //
      // store the mesh points
      // convert from Z-up to Y-up
      // x = lon
      // y = alt
      // z = -lat (works for northern hemisphere only)
      //

      float* p_points_data = reinterpret_cast<float*>(p_mesh_data);

      tbb::parallel_for(
          tbb::blocked_range<int64_t>(0, num_points),
          [&](const tbb::blocked_range<int64_t>& r) {
            const auto start_idx = r.begin();
            const auto end_idx = r.end();
            for (int64_t i = start_idx; i < end_idx; ++i) {
              float wx = float(x[i] - x_min);
              float wy = float(z[i]);
              float wz = -float(y[i] - y_min);
              // compute grid_index from point
              auto const grid_index_x = int((x[i] - x_min) * x_scale_input_to_bin);
              auto const grid_index_y = int((y[i] - y_min) * y_scale_input_to_bin);
              assert(grid_index_x >= 0 && grid_index_x < grid_size_x);
              assert(grid_index_y >= 0 && grid_index_y < grid_size_y);
              auto const grid_index = (grid_index_y * grid_size_x) + grid_index_x;
              auto const data_index = grid_index * 3;
              p_points_data[data_index] = wx;
              p_points_data[data_index + 1] = wy;
              p_points_data[data_index + 2] = wz;
            }
          });

      p_mesh_data += (num_points * 3);

      //
      // store the indices count
      //

      *p_mesh_data++ = num_indices;

      //
      // store the indices for each triangle
      //

      int32_t* p_indices_data = p_mesh_data;

      auto const num_faces_x = grid_size_x - 1;
      auto const num_faces_y = grid_size_y - 1;
      tbb::parallel_for(tbb::blocked_range<int32_t>(0, num_faces_y),
                        [&](const tbb::blocked_range<int32_t>& r) {
                          const auto start_fy = r.begin();
                          const auto end_fy = r.end();
                          for (int64_t fy = start_fy; fy < end_fy; ++fy) {
                            for (int fx = 0; fx < num_faces_x; fx++) {
                              // square face indices
                              auto const index0 = (fy * grid_size_x) + fx;
                              auto const index1 = index0 + 1;
                              auto const index2 = index0 + grid_size_x;
                              auto const index3 = index2 + 1;
                              // the stride for this was wrong in Todd's TBB impl
                              auto idx = ((fy * num_faces_x) + fx) * 6;
                              // first triangle
                              p_indices_data[idx++] = index0;
                              p_indices_data[idx++] = index1;
                              p_indices_data[idx++] = index2;
                              // second triangle
                              p_indices_data[idx++] = index1;
                              p_indices_data[idx++] = index3;
                              p_indices_data[idx++] = index2;
                            }
                          }
                        });

      p_mesh_data += num_indices;

      //
      // store the face vertex count and value
      //

      *p_mesh_data++ = num_faces;
      *p_mesh_data++ = 3;

      //
      // compute extent
      //

      float min_x = p_points_data[0];
      float min_y = p_points_data[1];
      float min_z = p_points_data[2];
      float max_x = p_points_data[0];
      float max_y = p_points_data[1];
      float max_z = p_points_data[2];
      for (int32_t i = 1; i < num_points; i++) {
        auto const data_index = i * 3;
        auto const& x = p_points_data[data_index];
        auto const& y = p_points_data[data_index + 1];
        auto const& z = p_points_data[data_index + 2];
        min_x = std::min(min_x, x);
        min_y = std::min(min_y, y);
        min_z = std::min(min_z, z);
        max_x = std::max(max_x, x);
        max_y = std::max(max_y, y);
        max_z = std::max(max_z, z);
      }

      //
      // store extent
      //

      float* p_extent_data = reinterpret_cast<float*>(p_mesh_data);

      p_extent_data[0] = min_x;
      p_extent_data[1] = min_y;
      p_extent_data[2] = min_z;
      p_extent_data[3] = max_x;
      p_extent_data[4] = max_y;
      p_extent_data[5] = max_z;

      p_mesh_data += 6;
    } else if (mesh_type == MeshType::kStepped) {
      // unlike the interpolated mesh, where the extents are in the
      // middles of the outermost bins, the stepped mesh extents cover
      // the outer bins completely
      auto const half_a_bin_x = 0.5f / x_scale_input_to_bin;
      auto const half_a_bin_z = -0.5f / y_scale_input_to_bin;

      //
      // store the points count
      //

      *p_mesh_data++ = num_points;

      // store the mesh points
      // convert from Z-up to Y-up
      // x = lon
      // y = alt
      // z = -lat (works for northern hemisphere only)

      float* p_points_data = reinterpret_cast<float*>(p_mesh_data);

      tbb::parallel_for(
          tbb::blocked_range<int64_t>(0, num_points),
          [&](const tbb::blocked_range<int64_t>& r) {
            const auto start_idx = r.begin();
            const auto end_idx = r.end();
            for (int64_t i = start_idx; i < end_idx; ++i) {
              float wx = float(x[i] - x_min);
              float wy = float(z[i]);
              float wz = -float(y[i] - y_min);
              // compute grid_index from point
              auto const grid_index_x = int((x[i] - x_min) * x_scale_input_to_bin);
              auto const grid_index_y = int((y[i] - y_min) * y_scale_input_to_bin);
              assert(grid_index_x >= 0 && grid_index_x < grid_size_x);
              assert(grid_index_y >= 0 && grid_index_y < grid_size_y);
              auto const grid_index = ((grid_index_y * grid_size_x) + grid_index_x) * 4;
              auto data_index = grid_index * 3;
              // LL
              p_points_data[data_index++] = wx - half_a_bin_x;
              p_points_data[data_index++] = wy;
              p_points_data[data_index++] = wz - half_a_bin_z;
              // LR
              p_points_data[data_index++] = wx + half_a_bin_x;
              p_points_data[data_index++] = wy;
              p_points_data[data_index++] = wz - half_a_bin_z;
              // UR
              p_points_data[data_index++] = wx + half_a_bin_x;
              p_points_data[data_index++] = wy;
              p_points_data[data_index++] = wz + half_a_bin_z;
              // UL
              p_points_data[data_index++] = wx - half_a_bin_x;
              p_points_data[data_index++] = wy;
              p_points_data[data_index++] = wz + half_a_bin_z;
            }
          });

      p_mesh_data += (num_points * 3);

      //
      // store the indices count
      //

      *p_mesh_data++ = num_indices;

      //
      // store the indices for each triangle
      //

      int32_t* p_indices_data = p_mesh_data;

      // Calculate indices for each quad
      // can't TBB this one
      int32_t indices_index = 0;
      for (int32_t y = 0; y < grid_size_y; y++) {
        for (int32_t x = 0; x < grid_size_x; x++) {
          // the horizontal face
          auto const point_index = ((y * grid_size_x) + x) * 4;
          p_indices_data[indices_index++] = point_index;
          p_indices_data[indices_index++] = point_index + 1;
          p_indices_data[indices_index++] = point_index + 2;
          p_indices_data[indices_index++] = point_index + 3;
          // bin to +X?
          if (x < grid_size_x - 1) {
            auto const next_bin = 4;
            // height differs?
            // @TODO(se) STORE ALL FACES FOR NOW, make varlen again later
            if (true) {  // points[point_index][1] != points[point_index + next_bin][1]) {
              // vertical face to +X
              p_indices_data[indices_index++] = point_index + 1;
              p_indices_data[indices_index++] = point_index + next_bin;
              p_indices_data[indices_index++] = point_index + next_bin + 3;
              p_indices_data[indices_index++] = point_index + 2;
            }
          }
          // bin to +Y?
          if (y < grid_size_y - 1) {
            auto const next_bin = grid_size_x * 4;
            // height differs?
            // @TODO(se) STORE ALL FACES FOR NOW, make varlen again later
            if (true) {  // points[point_index][1] != points[point_index + next_bin][1]) {
              // vertical face to +X
              p_indices_data[indices_index++] = point_index + 2;
              p_indices_data[indices_index++] = point_index + next_bin + 1;
              p_indices_data[indices_index++] = point_index + next_bin;
              p_indices_data[indices_index++] = point_index + 3;
            }
          }
        }
      }
      assert(indices_index == num_indices);

      p_mesh_data += num_indices;

      //
      // store the face vertex count and value
      //

      *p_mesh_data++ = num_faces;
      *p_mesh_data++ = 4;

      //
      // compute extent
      //

      float min_x = p_points_data[0];
      float min_y = p_points_data[1];
      float min_z = p_points_data[2];
      float max_x = p_points_data[0];
      float max_y = p_points_data[1];
      float max_z = p_points_data[2];
      for (int32_t i = 1; i < grid_size * 4; i++) {
        auto const data_index = i * 3;
        auto const& x = p_points_data[data_index];
        auto const& y = p_points_data[data_index + 1];
        auto const& z = p_points_data[data_index + 2];
        min_x = std::min(min_x, x);
        min_y = std::min(min_y, y);
        min_z = std::min(min_z, z);
        max_x = std::max(max_x, x);
        max_y = std::max(max_y, y);
        max_z = std::max(max_z, z);
      }

      //
      // store extent
      //

      float* p_extent_data = reinterpret_cast<float*>(p_mesh_data);

      p_extent_data[0] = min_x;
      p_extent_data[1] = min_y;
      p_extent_data[2] = min_z;
      p_extent_data[3] = max_x;
      p_extent_data[4] = max_y;
      p_extent_data[5] = max_z;

      p_mesh_data += 6;
    } else {
      std::cout << "ERROR: Unknown mesh type" << std::endl;
      assert(false);
    }
  }

  //
  // store world position
  //

  double world_position[3] = {tile_origin_x, 0.0, -tile_origin_y};

  std::memcpy(p_mesh_data, &world_position[0], sizeof(double) * 3);

  p_mesh_data += 6;

  //
  // did we generate the expected size of data?
  //

  assert(p_mesh_data - mesh_data == total_size);

  std::cout << "DEBUG: export_grid_mesh time: " << timer_stop(total_timer) << "ms"
            << std::endl;

  mesh_data_size = total_size;
  return mesh_data;
}

template int32_t* export_grid_mesh(const MeshType mesh_type,
                                   const double tile_origin_x,
                                   const double tile_origin_y,
                                   const int32_t grid_size_x,
                                   const int32_t grid_size_y,
                                   const float x_min,
                                   const float y_min,
                                   const float x_scale_input_to_bin,
                                   const float y_scale_input_to_bin,
                                   const float* x,
                                   const float* y,
                                   const float* z,
                                   const int64_t num_rows,
                                   int32_t& mesh_data_size);

template int32_t* export_grid_mesh(const MeshType mesh_type,
                                   const double tile_origin_x,
                                   const double tile_origin_y,
                                   const int32_t grid_size_x,
                                   const int32_t grid_size_y,
                                   const double x_min,
                                   const double y_min,
                                   const double x_scale_input_to_bin,
                                   const double y_scale_input_to_bin,
                                   const double* x,
                                   const double* y,
                                   const float* z,
                                   const int64_t num_rows,
                                   int32_t& mesh_data_size);

////////////////////////////////////////////////////////////////////////////////////////////////
// EXPORT FREE
////////////////////////////////////////////////////////////////////////////////////////////////

void export_free(void* p) {
  assert(p != nullptr);
  free(p);
}

////////////////////////////////////////////////////////////////////////////////////////////////
// EXPORT TERRAIN TEXTURE
////////////////////////////////////////////////////////////////////////////////////////////////

template <typename TXY, typename TA>
int8_t* export_terrain_texture(const int32_t grid_size_x,
                               const int32_t grid_size_y,
                               const TXY x_min,
                               const TXY y_min,
                               const TXY x_scale_input_to_bin,
                               const TXY y_scale_input_to_bin,
                               const TXY* x,
                               const TXY* y,
                               const TA** attrs,
                               const int32_t num_attrs,
                               const int64_t num_points,
                               int32_t& num_png_bytes) {
  auto total_timer = timer_start();

  // validate sizes
  // can only generate mesh if the result set fully populates the grid
  if (!is_grid_size_valid(grid_size_x, grid_size_y, num_points)) {
    throw std::runtime_error("Invalid grid sizes");
  }

  auto const grid_size =
      static_cast<int64_t>(grid_size_x) * static_cast<int64_t>(grid_size_y);

  if (num_attrs > 3) {
    throw std::runtime_error("Maximum 3 attributes");
  }

  auto const pack_r = num_attrs >= 1;
  auto const pack_g = num_attrs >= 2;
  auto const pack_b = num_attrs >= 3;

  std::vector<uint8_t> image_bytes(grid_size * 3, 0);
  for (int i = 0; i < grid_size; i++) {
    // values to pack
    auto const rf = pack_r ? attrs[0][i] : 0.0f;
    auto const gf = pack_g ? attrs[1][i] : 0.0f;
    auto const bf = pack_b ? attrs[2][i] : 0.0f;
    // convert to 8-bit
    auto const rb = static_cast<uint8_t>(fabs(rf));
    auto const gb = static_cast<uint8_t>(fabs(gf));
    auto const bb = static_cast<uint8_t>(fabs(bf));
    // compute grid_index from point
    auto const grid_index_x = int((x[i] - x_min) * x_scale_input_to_bin);
    auto const grid_index_y = int((y[i] - y_min) * y_scale_input_to_bin);
    auto const grid_index = (grid_index_y * grid_size_x) + grid_index_x;
    // pixel byte index
    auto index = grid_index * 3;
    // store values
    image_bytes[index++] = rb;
    image_bytes[index++] = gb;
    image_bytes[index++] = bb;
  }

  WritePNGContext context;
  stbi_write_png_to_func(write_png_func,
                         &context,
                         grid_size_x,
                         grid_size_y,
                         3,
                         image_bytes.data(),
                         grid_size_x * 3);

  std::cout << "DEBUG: export_terrain_texture took: " << timer_stop(total_timer) << " ms"
            << std::endl;

  num_png_bytes = context.num_png_bytes;
  return context.png_bytes;
}

template int8_t* export_terrain_texture(const int32_t grid_size_x,
                                        const int32_t grid_size_y,
                                        const float x_min,
                                        const float y_min,
                                        const float x_scale_input_to_bin,
                                        const float y_scale_input_to_bin,
                                        const float* x,
                                        const float* y,
                                        const float** attrs,
                                        const int32_t num_attrs,
                                        const int64_t num_rows,
                                        int32_t& num_png_bytes);

template int8_t* export_terrain_texture(const int32_t grid_size_x,
                                        const int32_t grid_size_y,
                                        const double x_min,
                                        const double y_min,
                                        const double x_scale_input_to_bin,
                                        const double y_scale_input_to_bin,
                                        const double* x,
                                        const double* y,
                                        const float** attrs,
                                        const int32_t num_attrs,
                                        const int64_t num_rows,
                                        int32_t& num_png_bytes);

////////////////////////////////////////////////////////////////////////////////////////////////
// EXPORT BUILDINGS TEXTURE
////////////////////////////////////////////////////////////////////////////////////////////////

template <typename TA>
int8_t* export_buildings_texture(const int64_t* rowid,
                                 const TA** attrs,
                                 const int32_t num_attrs,
                                 const int64_t num_rows,
                                 int32_t& num_patches_xy,
                                 int32_t& num_png_bytes) {
  auto total_timer = timer_start();

  if (num_attrs > 3) {
    throw std::runtime_error("Maximum 3 attributes");
  }

  // render 5x5 patches
  // @TODO(se) get filtering config and maybe reduce this to 3x3
  static constexpr int32_t kPatchSize = 5;

  // find actual rowid range (we may not have all the rows)
  auto min_rowid = rowid[0];
  auto max_rowid = rowid[0];
  for (int64_t i = 1; i < num_rows; i++) {
    min_rowid = std::min(min_rowid, rowid[i]);
    max_rowid = std::max(max_rowid, rowid[i]);
  }

  // the minimum number of patches we need
  // @TODO(se) skip rowids below min_rowid
  // that will require another material param, though
  auto const min_num_patches = max_rowid + 1;

  // pack rowids into minimal NxN texture
  num_patches_xy = static_cast<int32_t>(ceil(sqrt(static_cast<double>(min_num_patches))));
  auto const num_pixels_xy = num_patches_xy * kPatchSize;
  auto const num_pixels = num_pixels_xy * num_pixels_xy;

  // sanity check
  if (num_pixels_xy > 16384) {
    throw std::runtime_error(
        "Cannot export buildings texture; texture size limit exceeded");
  }

  std::cout << "DEBUG: Rows        " << num_rows << std::endl;
  std::cout << "DEBUG: Min rowid   " << min_rowid << std::endl;
  std::cout << "DEBUG: Max rowid   " << max_rowid << std::endl;
  std::cout << "DEBUG: Min Patches " << min_num_patches << std::endl;
  std::cout << "DEBUG: Tiles       " << num_patches_xy << "x" << num_patches_xy
            << std::endl;
  std::cout << "DEBUG: Pixels      " << num_pixels_xy << "x" << num_pixels_xy
            << std::endl;

  std::vector<uint8_t> image_bytes(num_pixels * 3, 0);

  auto const pack_r = num_attrs >= 1;
  auto const pack_g = num_attrs >= 2;
  auto const pack_b = num_attrs >= 3;

  for (int64_t i = 0; i < num_rows; i++) {
    // values to pack
    auto const rf = pack_r ? attrs[0][i] : 0.0f;
    auto const gf = pack_g ? attrs[1][i] : 0.0f;
    auto const bf = pack_b ? attrs[2][i] : 0.0f;
    // convert to 8-bit
    auto const rb = static_cast<uint8_t>(fabs(rf));
    auto const gb = static_cast<uint8_t>(fabs(gf));
    auto const bb = static_cast<uint8_t>(fabs(bf));
    // patch coords from this rowid
    // image must be flipped vertically
    auto const patch_index = static_cast<int32_t>(rowid[i]);
    auto const patch_x = patch_index % num_patches_xy;
    auto const patch_y = (num_patches_xy - 1) - (patch_index / num_patches_xy);
    // fill patch
    auto const pixel_x_start = patch_x * kPatchSize;
    auto const pixel_y_start = patch_y * kPatchSize;
    for (int32_t y = 0; y < kPatchSize; y++) {
      auto const pixel_y = pixel_y_start + y;
      auto const pixel_start = (pixel_y * num_pixels_xy) + pixel_x_start;
      auto index = pixel_start * 3;
      for (int32_t x = 0; x < kPatchSize; x++) {
        // insert values
        image_bytes[index++] = rb;
        image_bytes[index++] = gb;
        image_bytes[index++] = bb;
      }
    }
  }

  WritePNGContext context;
  stbi_write_png_to_func(write_png_func,
                         &context,
                         num_pixels_xy,
                         num_pixels_xy,
                         3,
                         image_bytes.data(),
                         num_pixels_xy * 3);

  std::cout << "DEBUG: export_buildings_texture took: " << timer_stop(total_timer)
            << " ms" << std::endl;

  num_png_bytes = context.num_png_bytes;
  return context.png_bytes;
}

template int8_t* export_buildings_texture(const int64_t* rowid,
                                          const float** attrs,
                                          const int32_t num_attrs,
                                          const int64_t num_rows,
                                          int32_t& num_patches_xy,
                                          int32_t& num_png_bytes);

////////////////////////////////////////////////////////////////////////////////////////////////
// EXPORT POLYGONS
////////////////////////////////////////////////////////////////////////////////////////////////

#define EXPORT_POLYGONS_DEBUG 0

class Polygon {
 public:
  using Points = std::vector<p2t::Point>;
  using TriangleIndices = std::vector<std::array<int32_t, 3>>;

  Polygon() = delete;
  explicit Polygon(const double* coords,
                   const int32_t* ring_sizes,
                   const int32_t first_ring,
                   const int32_t num_rings) {
    // find max total points for this polygon
    int32_t max_points = 0;
    for (int32_t ring = first_ring; ring < first_ring + num_rings; ring++) {
      max_points += ring_sizes[ring];
    }

    // reserve points
    points_.reserve(max_points);

    // find ring_start for this polygon
    int32_t ring_start = 0;
    for (int32_t ring = 0; ring < first_ring; ring++) {
      auto const& ring_size = ring_sizes[ring];
      ring_start += ring_size;
    }

    // build polygon
    // first ring is exterior
    // second and subsequent rings are holes
#if EXPORT_HOLES
    for (int32_t ring = first_ring; ring < first_ring + num_rings; ring++) {
      auto const& ring_size = ring_sizes[ring];
      addRing(coords, ring_start, ring_size);
      ring_start += ring_size;
    }
#else
    addRing(coords, ring_start, ring_sizes[first_ring]);
#endif
  }

  const Points& getPoints() const { return points_; }

  const TriangleIndices& getTriangleIndices() {
    if (triangle_indices_.size() == 0) {
      triangulate();
    }
    return triangle_indices_;
  }

 private:
  struct point_comparator {
    bool operator()(const p2t::Point& a, const p2t::Point& b) const {
      return (a.x == b.x && a.y < b.y) || (a.x < b.x);
    }
  };

  std::vector<p2t::Point> points_;
  std::map<p2t::Point, int32_t, point_comparator> point_indices_;

  std::unique_ptr<p2t::CDT> triangulator_;
  TriangleIndices triangle_indices_;

  void addRing(const double* coords, const int32_t ring_start, const int32_t ring_size) {
    // temporary storage
    std::map<p2t::Point, int32_t, point_comparator> ring_point_indices;
    std::vector<p2t::Point*> ring_point_ptrs;

    // build ring, skipping duplicate points
    int32_t index = points_.size();
    for (int32_t i = 0; i < ring_size; i++) {
      auto const x = *coords++;
      auto const y = *coords++;
      auto const [itr, emplaced] =
          ring_point_indices.try_emplace(p2t::Point(x, y), index);
      if (!emplaced) {
        std::cout << "WARNING: Skipping duplicate point in ring" << std::endl;
        continue;
      }
      assert(static_cast<size_t>(index) == points_.size());
      points_.emplace_back(x, y);
      ring_point_ptrs.push_back(&points_[index]);
      index++;
    }

    // add to triangulator
    if (!triangulator_) {
#if EXPORT_POLYGONS_DEBUG
      std::cout << "DEBUG:     adding ring with " << ring_size << " points" << std::endl;
#endif
      triangulator_ = std::make_unique<p2t::CDT>(ring_point_ptrs);
    } else {
#if EXPORT_POLYGONS_DEBUG
      std::cout << "DEBUG:     adding hole with " << ring_size << " points" << std::endl;
#endif
      triangulator_->AddHole(ring_point_ptrs);
    }

    // add to overall indices
    for (auto const& rpi : ring_point_indices) {
      auto const [itr, emplaced] = point_indices_.try_emplace(rpi.first, rpi.second);
      if (!emplaced) {
        std::cout << "WARNING: Found duplicate point in hole" << std::endl;
      }
    }
  }

  void triangulate() {
    // triangulate and build triangle indices list
    triangulator_->Triangulate();
    for (auto const& triangle : triangulator_->GetTriangles()) {
      auto i0 = point_indices_.find(*triangle->GetPoint(0))->second;
      auto i1 = point_indices_.find(*triangle->GetPoint(1))->second;
      auto i2 = point_indices_.find(*triangle->GetPoint(2))->second;
      if (static_cast<size_t>(i0) >= points_.size() ||
          static_cast<size_t>(i1) >= points_.size() ||
          static_cast<size_t>(i2) >= points_.size()) {
        std::cout << "WARNING: skipping bad triangle" << std::endl;
        i0 = i1 = i2 = 0;
      }
      triangle_indices_.emplace_back(std::array<int32_t, 3>{i0, i1, i2});
    }
  }
};

void export_polygons(const bool do_heights,
                     const int64_t num_rows,
                     const int64_t* rowids,
                     const double** row_coords,
                     const int32_t* row_num_coords,
                     const int32_t** row_ring_sizes,
                     const int32_t* row_num_ring_sizes,
                     const int32_t** row_poly_rings,
                     const int32_t* row_num_poly_rings,
                     const double* row_centroids_x,
                     const double* row_centroids_y,
                     const float* row_base_elevations,
                     const float* row_heights,
                     int32_t**& row_mesh_data,
                     int32_t*& row_mesh_data_size) {
  auto poly_timer = timer_start();

  // allocate for return
  row_mesh_data = reinterpret_cast<int32_t**>(malloc(num_rows * sizeof(void*)));
  row_mesh_data_size = reinterpret_cast<int32_t*>(malloc(num_rows * sizeof(int32_t)));
  if (!row_mesh_data || !row_mesh_data_size) {
    if (row_mesh_data) {
      free(row_mesh_data);
    }
    if (row_mesh_data_size) {
      free(row_mesh_data_size);
    }
    row_mesh_data = nullptr;
    row_mesh_data_size = nullptr;
    std::cout << "ERROR: failed to allocate memory for polygon export" << std::endl;
    return;
  }

  // initialize
  std::memset(row_mesh_data, 0, num_rows * sizeof(void*));
  std::memset(row_mesh_data_size, 0, num_rows * sizeof(int32_t));

  // process rows
  for (int64_t row = 0; row < num_rows; row++) {
    // this row
    auto const rowid = rowids[row];
    auto const* coords = row_coords[row];
    auto const* ring_sizes = row_ring_sizes[row];
    auto const* poly_rings = row_poly_rings[row];
    auto const& num_poly_rings = row_num_poly_rings[row];
    auto const centroid_x = row_centroids_x[row];
    auto const centroid_y = row_centroids_y[row];
    auto const base_elevation = row_base_elevations[row];
    auto const height = do_heights ? row_heights[row] : 0.0f;

    //
    // first pass
    // build polygon for each ring and get all counts
    //

    int32_t total_num_points{};
    int32_t total_num_indices{};
    int32_t total_num_face_vertex_counts{};

    std::vector<Polygon> polygons;
    try {
      int32_t first_ring = 0;
      for (int32_t poly = 0; poly < num_poly_rings; poly++) {
        // build polygon
        auto const& num_rings = poly_rings[poly];
        polygons.emplace_back(coords, ring_sizes, first_ring, num_rings);
        first_ring += num_rings;

        // count points
        auto const& polygon_points = polygons[poly].getPoints();
        auto const num_points = polygon_points.size();
        total_num_points += num_points;
        if (do_heights) {
          total_num_points += num_points;
        }

        // count indices
        auto const& triangle_indices = polygons[poly].getTriangleIndices();
        auto const num_triangles = triangle_indices.size();
        int32_t num_indices{};
        num_indices += (num_triangles * 3);
        if (do_heights) {
          num_indices += (num_triangles * 3);
          num_indices += (num_points * 6);
        }
        assert(num_indices % 3 == 0);
        total_num_indices += num_indices;

        // count face vertex counts
        total_num_face_vertex_counts += (num_indices / 3);
      }
    } catch (std::runtime_error& e) {
      std::cout << "DEBUG: failed to triangulate polygon for rowid " << rowid << " ("
                << e.what() << "), skipping..." << std::endl;
      polygons.clear();
      total_num_points = 0;
      total_num_indices = 0;
      total_num_face_vertex_counts = 0;
    }

    //
    // allocate memory
    //

    auto const rowid_block_size = 2;
    auto const points_block_size = 1 + (total_num_points * 3);
    auto const indices_block_size = 1 + total_num_indices;
    auto const face_vertex_counts_block_size = 2;
    auto const extent_block_size = 6;
    auto const world_position_block_size = 6;

    auto const mesh_data_size = rowid_block_size + points_block_size +
                                indices_block_size + face_vertex_counts_block_size +
                                extent_block_size + world_position_block_size;

    int32_t* mesh_data =
        reinterpret_cast<int32_t*>(malloc(mesh_data_size * sizeof(int32_t)));
    if (!mesh_data) {
      row_mesh_data[row] = nullptr;
      row_mesh_data_size[row] = 0;
      std::cout << "ERROR: failed to allocate memory for polygon export" << std::endl;
      return;
    }

    int32_t* p_mesh_data = mesh_data;

    //
    // start pointers for each block
    //

    int64_t* p_rowid = reinterpret_cast<int64_t*>(p_mesh_data);
    p_mesh_data += 2;

    int32_t* p_num_points = p_mesh_data;
    p_mesh_data++;
    float* p_points = reinterpret_cast<float*>(p_mesh_data);
    p_mesh_data += (total_num_points * 3);

    int32_t* p_num_indices = p_mesh_data;
    p_mesh_data++;
    int32_t* p_indices = p_mesh_data;
    p_mesh_data += total_num_indices;

    int32_t* p_num_face_vertex_counts = p_mesh_data;
    p_mesh_data += 2;

    float* p_extent = reinterpret_cast<float*>(p_mesh_data);
    p_mesh_data += 6;

    double* p_world_position = reinterpret_cast<double*>(p_mesh_data);
    p_mesh_data += 6;

    //
    // second pass
    // fill in points and indices arrays and capture extent
    //

    float min_x = std::numeric_limits<float>::max();
    float min_y = std::numeric_limits<float>::max();
    float min_z = std::numeric_limits<float>::max();
    float max_x = std::numeric_limits<float>::min();
    float max_y = std::numeric_limits<float>::min();
    float max_z = std::numeric_limits<float>::min();

    int32_t points_index = 0;
    int32_t indices_index = 0;

    if (total_num_points > 0 && total_num_indices > 0 &&
        total_num_face_vertex_counts > 0) {
      for (int32_t poly = 0; poly < num_poly_rings; poly++) {
        // Add the mesh points
        // Convert from Z-up to Y-up
        // x = lon
        // y = alt
        // z = -lat (works for northern hemisphere only)
        auto const& polygon_points = polygons[poly].getPoints();
        auto const num_points = polygon_points.size();
        for (size_t i = 0; i < num_points; i++) {
          float x = float(polygon_points[i].x - centroid_x);
          float y = 0.0f;
          float z = float(centroid_y - polygon_points[i].y);
          p_points[points_index++] = x;
          p_points[points_index++] = y;
          p_points[points_index++] = z;
          min_x = std::min(min_x, x);
          min_y = std::min(min_y, y);
          min_z = std::min(min_z, z);
          max_x = std::max(max_x, x);
          max_y = std::max(max_y, y);
          max_z = std::max(max_z, z);
        }
        if (do_heights) {
          for (size_t i = 0; i < num_points; i++) {
            float x = float(polygon_points[i].x - centroid_x);
            float y = height;
            float z = float(centroid_y - polygon_points[i].y);
            p_points[points_index++] = x;
            p_points[points_index++] = y;
            p_points[points_index++] = z;
            min_y = std::min(min_y, y);
            max_y = std::max(max_y, y);
          }
        }

        // Calculate indices for each triangle
        auto const& triangle_indices = polygons[poly].getTriangleIndices();
        auto const num_triangles = triangle_indices.size();
        // 2D/bottom
        for (size_t i = 0; i < num_triangles; i++) {
          p_indices[indices_index++] = triangle_indices[i][0];
          p_indices[indices_index++] = triangle_indices[i][1];
          p_indices[indices_index++] = triangle_indices[i][2];
        }
        if (do_heights) {
          // 3D top
          for (size_t i = 0; i < num_triangles; i++) {
            p_indices[indices_index++] = triangle_indices[i][0] + num_points;
            p_indices[indices_index++] = triangle_indices[i][1] + num_points;
            p_indices[indices_index++] = triangle_indices[i][2] + num_points;
          }
          // 3D sides
          for (size_t i = 0; i < num_points; i++) {
            // @TODO(se) is this the right winding order?
            // rings are clockwise, so start in the lower-right corner of a side quad?
            // modulo the +1s
            // first triangle (LR, LL, TR)
            p_indices[indices_index++] = i;
            p_indices[indices_index++] = (i + 1) % num_points;
            p_indices[indices_index++] = i + num_points;
            // second triangle (LL, TL, TR)
            p_indices[indices_index++] = (i + 1) % num_points;
            p_indices[indices_index++] = ((i + 1) % num_points) + num_points;
            p_indices[indices_index++] = i + num_points;
          }
        }
      }
    }

    //
    // fill in remaining data
    //

    // rowid
    p_rowid[0] = rowid;

    // points
    p_num_points[0] = total_num_points;

    // indices
    p_num_indices[0] = total_num_indices;

    // face vertex counts and value
    p_num_face_vertex_counts[0] = total_num_face_vertex_counts;
    p_num_face_vertex_counts[1] = 3;

    // extent
    p_extent[0] = min_x;
    p_extent[1] = min_y;
    p_extent[2] = min_z;
    p_extent[3] = max_x;
    p_extent[4] = max_y;
    p_extent[5] = max_z;

    // world position
    p_world_position[0] = centroid_x;
    p_world_position[1] = double(base_elevation);
    p_world_position[2] = -centroid_y;

    //
    // store pointer and size
    //

    row_mesh_data[row] = mesh_data;
    row_mesh_data_size[row] = mesh_data_size;

    //
    // progress report
    //
    if (row > 0 && (row % 1000) == 0) {
      std::cout << "DEBUG: processed " << row << " rows..." << std::endl;
    }
  }

  std::cout << "DEBUG: export " << num_rows
            << " polygon rows took: " << timer_stop(poly_timer) << " ms" << std::endl;
}

}  // end namespace omniverse_connector
