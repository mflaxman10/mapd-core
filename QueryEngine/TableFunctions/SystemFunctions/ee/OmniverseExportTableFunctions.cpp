#include "OmniverseExportTableFunctions.hpp"

#ifndef __CUDACC__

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
