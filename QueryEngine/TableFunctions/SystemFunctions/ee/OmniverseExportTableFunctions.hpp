/*
 * Copyright 2022 HEAVY.AI, Inc.
 */

#pragma once
#ifndef __CUDACC__

#include "QueryEngine/TableFunctions/SystemFunctions/ee/OmniverseConnector.h"
#include "QueryEngine/TableFunctions/SystemFunctions/os/Shared/TableFunctionsCommon.hpp"
#include "QueryEngine/TableFunctions/SystemFunctions/os/Shared/TableFunctionsStats.hpp"
#include "QueryEngine/heavydbTypes.h"

// clang-format off
/*
  UDTF: tf_export_ov_terrain_texture__cpu_template(TableFunctionManager, 
  Cursor<Column<TXY> x, Column<TXY> y, ColumnList<TA> attrs> data,
  TextEncodingNone stats_requests) ->
  Column<TextEncodingDict> stat_name | input_id=args<>, Column<TA> stat_val, Column<Array<int8_t>> png_bytes, TXY=[float, double], TA=[float]
*/
// clang-format on

template <typename TXY, typename TA>
NEVER_INLINE HOST int32_t
tf_export_ov_terrain_texture__cpu_template(TableFunctionManager& mgr,
                                           const Column<TXY>& x,
                                           const Column<TXY>& y,
                                           const ColumnList<TA>& attrs,
                                           const TextEncodingNone& stats_requests_json,
                                           Column<TextEncodingDict>& stat_names,
                                           Column<TA>& stat_vals,
                                           Column<Array<int8_t>>& png_bytes) {
  const int64_t num_points = x.size();

  std::vector<const TA*> attr_ptrs;
  for (int64_t attr_idx = 0; attr_idx < attrs.numCols(); ++attr_idx) {
    attr_ptrs.emplace_back(reinterpret_cast<const TA*>(attrs.ptrs_[attr_idx]));
  }

  // fetch values from the key/value store
  std::cout << "DEBUG: fetching values..." << std::endl;
  int64_t geo_raster_num_x_bins{}, geo_raster_num_y_bins{};
  double geo_raster_x_min{}, geo_raster_y_min{};
  double geo_raster_x_scale_input_to_bin{}, geo_raster_y_scale_input_to_bin{};
  mgr.get_metadata("geo_raster_num_x_bins", geo_raster_num_x_bins);
  mgr.get_metadata("geo_raster_num_y_bins", geo_raster_num_y_bins);
  mgr.get_metadata("geo_raster_x_min", geo_raster_x_min);
  mgr.get_metadata("geo_raster_y_min", geo_raster_y_min);
  mgr.get_metadata("geo_raster_x_scale_input_to_bin", geo_raster_x_scale_input_to_bin);
  mgr.get_metadata("geo_raster_y_scale_input_to_bin", geo_raster_y_scale_input_to_bin);

  std::cout << "DEBUG: geo_raster_num_x_bins = " << geo_raster_num_x_bins << std::endl;
  std::cout << "DEBUG: geo_raster_num_y_bins = " << geo_raster_num_y_bins << std::endl;
  std::cout << "DEBUG: geo_raster_x_min = " << geo_raster_x_min << std::endl;
  std::cout << "DEBUG: geo_raster_y_min = " << geo_raster_y_min << std::endl;
  std::cout << "DEBUG: geo_raster_x_scale_input_to_bin = "
            << geo_raster_x_scale_input_to_bin << std::endl;
  std::cout << "DEBUG: geo_raster_y_scale_input_to_bin = "
            << geo_raster_y_scale_input_to_bin << std::endl;

  try {
    // export texture as PNG into allocated buffer
    int32_t num_png_bytes{};
    int8_t* these_png_bytes = omniverse_connector::export_terrain_texture(
        geo_raster_num_x_bins,
        geo_raster_num_y_bins,
        static_cast<TXY>(geo_raster_x_min),
        static_cast<TXY>(geo_raster_y_min),
        static_cast<TXY>(geo_raster_x_scale_input_to_bin),
        static_cast<TXY>(geo_raster_y_scale_input_to_bin),
        x.ptr_,
        y.ptr_,
        attr_ptrs.data(),
        attr_ptrs.size(),
        num_points,
        num_png_bytes);

    // configure output array columns and row
    // png_bytes is output column 2
    // only the first row has content, so the total is still just num_png_bytes
    mgr.set_output_array_values_total_number(2, num_png_bytes);

    // do stats
    auto stats_requests = parse_stats_requests_json(stats_requests_json, attrs.numCols());
    compute_stats_requests(attrs, stats_requests);
    const int64_t num_stats = stats_requests.size();

    // we need at least one output row
    auto const num_rows = std::max(num_stats, int64_t(1));
    mgr.set_output_row_size(num_rows);

    // populate stats
    if (num_stats > 0) {
      populate_output_stats_cols(stat_names, stat_vals, stats_requests);
    } else {
      // no stats, but put something in row 0 of those columns
      stat_names[0] = 0;
      stat_vals[0] = static_cast<TA>(0);
    }

    // copy PNG bytes from allocated buffer to output column (row 0)
    Array<int8_t> png_bytes_array(these_png_bytes, num_png_bytes);
    png_bytes.setItem(0, png_bytes_array);

    // set empty array in all other rows
    Array<int8_t> empty_bytes_array(nullptr, 0);
    for (int64_t row = 1; row < num_stats; row++) {
      png_bytes.setItem(row, empty_bytes_array);
    }

    // free the allocated buffer
    omniverse_connector::export_free(these_png_bytes);

    // done, return rows
    return num_rows;
  } catch (std::exception& e) {
    const std::string err_msg = e.what();
    return mgr.ERROR_MESSAGE(err_msg);
  }
}

// clang-format off
/*
  UDTF: tf_export_ov_buildings_texture__cpu_template(TableFunctionManager, 
  Cursor<Column<int64_t> rowid, ColumnList<TA> attrs> data) ->
  Column<int32_t> num_patches_xy, Column<Array<int8_t>> png_bytes, TA=[float]
*/
// clang-format on

template <typename TA>
NEVER_INLINE HOST int32_t
tf_export_ov_buildings_texture__cpu_template(TableFunctionManager& mgr,
                                             const Column<int64_t>& rowid,
                                             const ColumnList<TA>& attrs,
                                             Column<int32_t>& num_patches_xy,
                                             Column<Array<int8_t>>& png_bytes) {
  const int64_t num_rows = rowid.size();

  std::vector<const TA*> attr_ptrs;
  for (int64_t attr_idx = 0; attr_idx < attrs.numCols(); ++attr_idx) {
    attr_ptrs.emplace_back(reinterpret_cast<const TA*>(attrs.ptrs_[attr_idx]));
  }

  try {
    // export texture as PNG into allocated buffer
    int32_t out_num_patches_xy{};
    int32_t num_png_bytes{};
    int8_t* these_png_bytes =
        omniverse_connector::export_buildings_texture(rowid.getPtr(),
                                                      attr_ptrs.data(),
                                                      attr_ptrs.size(),
                                                      num_rows,
                                                      out_num_patches_xy,
                                                      num_png_bytes);

    // configure output array columns and row
    mgr.set_output_array_values_total_number(1, num_png_bytes);
    mgr.set_output_row_size(1);

    // copy PNG bytes from allocated buffer to output column
    Array<int8_t> png_bytes_array(these_png_bytes, num_png_bytes);
    png_bytes.setItem(0, png_bytes_array);

    // free the allocated buffer
    omniverse_connector::export_free(these_png_bytes);

    // set the num_patches_xy output value
    num_patches_xy[0] = out_num_patches_xy;

    // done, return one row
    return 1;
  } catch (std::exception& e) {
    const std::string err_msg = e.what();
    return mgr.ERROR_MESSAGE(err_msg);
  }
}

// clang-format off
/*
  UDTF: tf_export_ov_grid_mesh__cpu_template(TableFunctionManager, 
  Cursor<Column<TXY> x, Column<TXY> y, Column<TZ> z> data,
  int32_t mesh_type, double tile_origin_x, double tile_origin_y) ->
  Column<Array<int32_t>> mesh_data_out, TXY=[float, double], TZ=[float]
*/
// clang-format on

template <typename TXY, typename TZ>
NEVER_INLINE HOST int32_t
tf_export_ov_grid_mesh__cpu_template(TableFunctionManager& mgr,
                                     const Column<TXY>& x,
                                     const Column<TXY>& y,
                                     const Column<TZ>& z,
                                     const int32_t mesh_type,
                                     const double tile_origin_x,
                                     const double tile_origin_y,
                                     Column<Array<int32_t>>& mesh_data_out) {
  const int64_t num_points = x.size();

  // fetch values from the key/value store
  std::cout << "DEBUG: fetching values..." << std::endl;
  int64_t geo_raster_num_x_bins{}, geo_raster_num_y_bins{};
  double geo_raster_x_min{}, geo_raster_y_min{};
  double geo_raster_x_scale_input_to_bin{}, geo_raster_y_scale_input_to_bin{};
  mgr.get_metadata("geo_raster_num_x_bins", geo_raster_num_x_bins);
  mgr.get_metadata("geo_raster_num_y_bins", geo_raster_num_y_bins);
  mgr.get_metadata("geo_raster_x_min", geo_raster_x_min);
  mgr.get_metadata("geo_raster_y_min", geo_raster_y_min);
  mgr.get_metadata("geo_raster_x_scale_input_to_bin", geo_raster_x_scale_input_to_bin);
  mgr.get_metadata("geo_raster_y_scale_input_to_bin", geo_raster_y_scale_input_to_bin);

  std::cout << "DEBUG: geo_raster_num_x_bins = " << geo_raster_num_x_bins << std::endl;
  std::cout << "DEBUG: geo_raster_num_y_bins = " << geo_raster_num_y_bins << std::endl;
  std::cout << "DEBUG: geo_raster_x_min = " << geo_raster_x_min << std::endl;
  std::cout << "DEBUG: geo_raster_y_min = " << geo_raster_y_min << std::endl;
  std::cout << "DEBUG: geo_raster_x_scale_input_to_bin = "
            << geo_raster_x_scale_input_to_bin << std::endl;
  std::cout << "DEBUG: geo_raster_y_scale_input_to_bin = "
            << geo_raster_y_scale_input_to_bin << std::endl;

  try {
    // export texture as PNG into allocated buffer
    int32_t mesh_data_size{};
    int32_t* mesh_data = omniverse_connector::export_grid_mesh(
        static_cast<omniverse_connector::MeshType>(mesh_type),
        tile_origin_x,
        tile_origin_y,
        geo_raster_num_x_bins,
        geo_raster_num_y_bins,
        static_cast<TXY>(geo_raster_x_min),
        static_cast<TXY>(geo_raster_y_min),
        static_cast<TXY>(geo_raster_x_scale_input_to_bin),
        static_cast<TXY>(geo_raster_y_scale_input_to_bin),
        x.ptr_,
        y.ptr_,
        z.ptr_,
        num_points,
        mesh_data_size);

    // configure output column and row
    mgr.set_output_array_values_total_number(0, mesh_data_size);
    mgr.set_output_row_size(1);

    // copy mesh data from allocated buffer to output column
    Array<int32_t> mesh_data_array(mesh_data, mesh_data_size);
    mesh_data_out.setItem(0, mesh_data_array);

    // free the allocated buffer
    omniverse_connector::export_free(mesh_data);

    // done, return one row
    return 1;
  } catch (std::exception& e) {
    const std::string err_msg = e.what();
    return mgr.ERROR_MESSAGE(err_msg);
  }
}

// clang-format off
/*
  UDTF: tf_export_ov_polygons_2d__cpu_template(TableFunctionManager,
  Cursor<Column<int64_t> rowid, Column<Array<double>> coords, Column<Array<int32_t>> ring_sizes,
  Column<Array<int32_t>> poly_rings, Column<double> centroids_x, Column<double> centroids_y, Column<float> base_elevations> polygons) ->
  Column<Array<int32>> mesh_data_out
*/
// clang-format on

NEVER_INLINE HOST int32_t
tf_export_ov_polygons_2d__cpu_template(TableFunctionManager& mgr,
                                       const Column<int64_t>& rowids,
                                       const Column<Array<double>>& coords,
                                       const Column<Array<int32_t>>& ring_sizes,
                                       const Column<Array<int32_t>>& poly_rings,
                                       const Column<double>& centroids_x,
                                       const Column<double>& centroids_y,
                                       const Column<float>& base_elevations,
                                       Column<Array<int32_t>>& mesh_data_out) {
  try {
    auto const num_rows = rowids.size();
    CHECK_EQ(num_rows, coords.size());
    CHECK_EQ(num_rows, ring_sizes.size());
    CHECK_EQ(num_rows, poly_rings.size());
    CHECK_EQ(num_rows, base_elevations.size());

    // convert incoming columns to simple T** arrays and sizes
    std::vector<const double*> raw_coords(num_rows);
    std::vector<const int32_t*> raw_ring_sizes(num_rows);
    std::vector<const int32_t*> raw_poly_rings(num_rows);
    std::vector<int32_t> num_coords(num_rows);
    std::vector<int32_t> num_ring_sizes(num_rows);
    std::vector<int32_t> num_poly_rings(num_rows);
    for (int64_t row = 0; row < num_rows; row++) {
      raw_coords[row] = coords[row].ptr;
      raw_ring_sizes[row] = ring_sizes[row].ptr;
      raw_poly_rings[row] = poly_rings[row].ptr;
      num_coords[row] = static_cast<int32_t>(coords[row].size);
      num_ring_sizes[row] = static_cast<int32_t>(ring_sizes[row].size);
      num_poly_rings[row] = static_cast<int32_t>(poly_rings[row].size);
    }

    // get mesh data
    int32_t** row_mesh_data{};
    int32_t* row_mesh_data_size{};
    omniverse_connector::export_polygons(false,
                                         num_rows,
                                         rowids.getPtr(),
                                         raw_coords.data(),
                                         num_coords.data(),
                                         raw_ring_sizes.data(),
                                         num_ring_sizes.data(),
                                         raw_poly_rings.data(),
                                         num_poly_rings.data(),
                                         centroids_x.getPtr(),
                                         centroids_y.getPtr(),
                                         base_elevations.getPtr(),
                                         nullptr,
                                         row_mesh_data,
                                         row_mesh_data_size);

    // did we get anything?
    if (!row_mesh_data || !row_mesh_data_size) {
      mgr.set_output_array_values_total_number(0, 0);
      mgr.set_output_row_size(0);
      return 0LL;
    }

    // get total size
    int64_t total_mesh_data_size{};
    for (int64_t row = 0; row < num_rows; row++) {
      total_mesh_data_size += row_mesh_data_size[row];
    }

    // allocate space for outputs
    mgr.set_output_array_values_total_number(0, total_mesh_data_size);
    mgr.set_output_row_size(num_rows);

    // copy mesh data to outputs
    for (int64_t row = 0; row < num_rows; row++) {
      Array<int32_t> mesh_data_array(row_mesh_data[row], row_mesh_data_size[row]);
      mesh_data_out.setItem(row, mesh_data_array);
    }

    // free mesh data
    for (int64_t row = 0; row < num_rows; row++) {
      omniverse_connector::export_free(row_mesh_data[row]);
    }
    omniverse_connector::export_free(row_mesh_data);
    omniverse_connector::export_free(row_mesh_data_size);

    // done
    return num_rows;
  } catch (std::exception& e) {
    const std::string err_msg = e.what();
    return mgr.ERROR_MESSAGE(err_msg);
  }
}

// clang-format off
/*
  UDTF: tf_export_ov_polygons_3d__cpu_template(TableFunctionManager,
  Cursor<Column<int64_t> rowid, Column<Array<double>> coords, Column<Array<int32_t>> ring_sizes,
  Column<Array<int32_t>> poly_rings, Column<double> centroids_x, Column<double> centroids_y, Column<float> base_elevations, Column<float> heights> polygons) ->
  Column<Array<int32>> mesh_data_out
*/
// clang-format on

NEVER_INLINE HOST int32_t
tf_export_ov_polygons_3d__cpu_template(TableFunctionManager& mgr,
                                       const Column<int64_t>& rowids,
                                       const Column<Array<double>>& coords,
                                       const Column<Array<int32_t>>& ring_sizes,
                                       const Column<Array<int32_t>>& poly_rings,
                                       const Column<double>& centroids_x,
                                       const Column<double>& centroids_y,
                                       const Column<float>& base_elevations,
                                       const Column<float>& heights,
                                       Column<Array<int32_t>>& mesh_data_out) {
  try {
    auto const num_rows = rowids.size();
    CHECK_EQ(num_rows, coords.size());
    CHECK_EQ(num_rows, ring_sizes.size());
    CHECK_EQ(num_rows, poly_rings.size());
    CHECK_EQ(num_rows, heights.size());
    CHECK_EQ(num_rows, base_elevations.size());

    // convert incoming columns to simple T** arrays and sizes
    std::vector<const double*> raw_coords(num_rows);
    std::vector<const int32_t*> raw_ring_sizes(num_rows);
    std::vector<const int32_t*> raw_poly_rings(num_rows);
    std::vector<int32_t> num_coords(num_rows);
    std::vector<int32_t> num_ring_sizes(num_rows);
    std::vector<int32_t> num_poly_rings(num_rows);
    for (int64_t row = 0; row < num_rows; row++) {
      raw_coords[row] = coords[row].ptr;
      raw_ring_sizes[row] = ring_sizes[row].ptr;
      raw_poly_rings[row] = poly_rings[row].ptr;
      num_coords[row] = static_cast<int32_t>(coords[row].size);
      num_ring_sizes[row] = static_cast<int32_t>(ring_sizes[row].size);
      num_poly_rings[row] = static_cast<int32_t>(poly_rings[row].size);
    }

    // get mesh data
    int32_t** row_mesh_data{};
    int32_t* row_mesh_data_size{};
    omniverse_connector::export_polygons(true,
                                         num_rows,
                                         rowids.getPtr(),
                                         raw_coords.data(),
                                         num_coords.data(),
                                         raw_ring_sizes.data(),
                                         num_ring_sizes.data(),
                                         raw_poly_rings.data(),
                                         num_poly_rings.data(),
                                         centroids_x.getPtr(),
                                         centroids_y.getPtr(),
                                         base_elevations.getPtr(),
                                         heights.getPtr(),
                                         row_mesh_data,
                                         row_mesh_data_size);

    // did we get anything?
    if (!row_mesh_data || !row_mesh_data_size) {
      mgr.set_output_array_values_total_number(0, 0);
      mgr.set_output_row_size(0);
      return 0LL;
    }

    // get total size
    int64_t total_mesh_data_size{};
    for (int64_t row = 0; row < num_rows; row++) {
      total_mesh_data_size += row_mesh_data_size[row];
    }

    // allocate space for outputs
    mgr.set_output_array_values_total_number(0, total_mesh_data_size);
    mgr.set_output_row_size(num_rows);

    // copy mesh data to outputs
    for (int64_t row = 0; row < num_rows; row++) {
      Array<int32_t> mesh_data_array(row_mesh_data[row], row_mesh_data_size[row]);
      mesh_data_out.setItem(row, mesh_data_array);
    }

    // free mesh data
    for (int64_t row = 0; row < num_rows; row++) {
      omniverse_connector::export_free(row_mesh_data[row]);
    }
    omniverse_connector::export_free(row_mesh_data);
    omniverse_connector::export_free(row_mesh_data_size);

    // done
    return num_rows;
  } catch (std::exception& e) {
    const std::string err_msg = e.what();
    return mgr.ERROR_MESSAGE(err_msg);
  }
}

#endif  // #ifndef __CUDACC__
