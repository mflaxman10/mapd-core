/*
 * Copyright 2022 HEAVY.AI, Inc.
 */

#pragma once

#ifdef HAVE_RF_PROP_TFS
#ifndef __CUDACC__

#include <mutex>
#include <vector>
#include "QueryEngine/heavydbTypes.h"

template <typename T>
inline double convert_power_watts_to_dbm(const T power_watts) {
  return log10(power_watts) * 10.0 + 30.0;
}

template <typename T>
inline double convert_power_dbm_to_watts(const T power_dbm) {
  return pow(10.0, (power_dbm - 30.0) * .1);
}

template <typename T>
struct GridCell {
  int32_t bin_idx;
  int32_t x_bin_idx;
  int32_t y_bin_idx;
  T xy_distance;
  T inverted_xy_distance;
  T xy_angle;
  int32_t parent_idx;

  void print() const {
    std::cout << "Bin idx: " << bin_idx << std::endl;
    std::cout << "X Bin idx: " << x_bin_idx << std::endl;
    std::cout << "Y Bin idx: " << y_bin_idx << std::endl;
    std::cout << "XY Distance: " << xy_distance << std::endl;
    std::cout << "XY Angle: " << xy_angle << std::endl;
    std::cout << "Parent idx: " << parent_idx << std::endl;
  }
};

template <typename T>
bool sort_by_distance(const GridCell<T>& a, const GridCell<T>& b) {
  return (a.xy_distance < b.xy_distance);
}

template <typename T>
struct RasterOffsets {
  RasterOffsets(const double radius,
                const double bin_dim,
                const bool only_first_quarter_radian = false);

  inline GridCell<T> getGridCell(const int32_t idx) const { return grid_cells_[idx]; }

  inline GridCell<T> getGridCellByBinIdx(const int32_t bin_idx) const {
    const int32_t permuted_idx = distance_bin_permuted_idxs_[bin_idx];
    return grid_cells_[permuted_idx];
  }

  inline GridCell<T> getGridCellByXYBinIdx(const int32_t x_bin_idx,
                                           const int32_t y_bin_idx) const {
    const int32_t bin_idx = x_y_bin_to_bin_index(
        x_bin_idx + bin_radius_, y_bin_idx + bin_radius_, grid_stride_);
    const int32_t permuted_idx = distance_bin_permuted_idxs_[bin_idx];
    return grid_cells_[permuted_idx];
  }

  inline int32_t getPermutedGridIdx(const int32_t x_bin_idx,
                                    const int32_t y_bin_idx) const {
    const int32_t bin_idx = x_y_bin_to_bin_index(
        x_bin_idx + bin_radius_, y_bin_idx + bin_radius_, grid_stride_);
    return distance_bin_permuted_idxs_[bin_idx];
  }

  const T radius_;
  const T bin_dim_;
  const int32_t bin_radius_;
  const int32_t grid_stride_;
  const int32_t num_grid_bins_;
  int32_t num_valid_grid_bins_;
  int32_t num_edge_bins_;
  std::vector<GridCell<T>> grid_cells_;
  std::vector<int32_t> distance_bin_permuted_idxs_;
};

template <typename T>
struct GridCellEnriched {
  T z_elevation;
  T max_obscured_slope;
  T ray_distance_squared;
};

struct PartitionInfo {
  static constexpr const int32_t invalid_partition_idx{-1};
  const int32_t num_primary_partitions;
  const int32_t num_secondary_partitions;
  const int32_t num_partitions;
  const int32_t num_elems;
  std::vector<std::pair<int32_t, int32_t>>
      partition_offsets_and_sizes;  // dense grid, has entries even for empty partitions
                                    // (denoted by 0 size)
  std::vector<int32_t> permuted_idxs;
  std::vector<int32_t> idx_partition_map;

  int32_t num_non_sparse_partitions{0};
  int32_t first_valid_element{0};

  PartitionInfo(const size_t num_primary_partitions,
                const size_t num_secondary_partitions,
                const size_t num_elems)
      : num_primary_partitions(num_primary_partitions)
      , num_secondary_partitions(num_secondary_partitions)
      , num_partitions(num_primary_partitions * num_secondary_partitions)
      , num_elems(num_elems)
      , partition_offsets_and_sizes(num_partitions, std::make_pair(-1, 0))
      , permuted_idxs(num_elems)
      , idx_partition_map(num_elems) {}

  inline int32_t get_permuted_idx(const int32_t input_idx) const {
    return permuted_idxs[input_idx];
  }

  inline int32_t get_partition_for_unpermuted_idx(const int32_t unpermuted_idx) const {
    return idx_partition_map[get_permuted_idx(unpermuted_idx)];
  }

  inline int32_t get_partition_for_permuted_idx(const int32_t permuted_idx) const {
    return idx_partition_map[permuted_idx];
  }

  void permute_by_partition();

  void fill_partition_offsets_and_sizes();
};

template <typename T>
PartitionInfo get_partition_info(const Column<T>& rf_source_sort_primary_dim,
                                 const Column<T>& rf_source_sort_secondary_dim,
                                 const T primary_dim_min,
                                 const T primary_dim_scale,
                                 const T secondary_dim_min,
                                 const T secondary_dim_scale,
                                 const int32_t partition_size,
                                 const int32_t num_primary_partitions,
                                 const int32_t num_secondary_partitions);

template <typename S, typename T>
void write_local_output(Column<T>& out_min_squared_distances,
                        Column<S>& out_max_signal_strength_source_ids,
                        std::vector<T>& local_min_squared_distances,
                        std::vector<S>& local_max_signal_strength_source_ids,
                        const std::pair<int64_t, int64_t>& centroid_partition,
                        const int64_t partition_size,
                        const int64_t num_x_partitions,
                        const int64_t num_y_partitions,
                        const int64_t num_global_x_bins,
                        const int64_t num_global_y_bins,
                        const T numeric_null_sentinel,
                        std::vector<std::mutex>& spatial_output_mutexes);

template <typename S, typename T>
void write_local_signal_dbm_output(Column<T>& out_max_signal_strength_dbm,
                                   Column<S>& out_max_signal_strength_source_ids,
                                   std::vector<T>& local_max_signal_dbms,
                                   std::vector<S>& local_max_signal_dbms_source_ids,
                                   const std::pair<int64_t, int64_t>& centroid_partition,
                                   const int64_t partition_size,
                                   const int64_t num_x_partitions,
                                   const int64_t num_y_partitions,
                                   const int64_t num_global_x_bins,
                                   const int64_t num_global_y_bins,
                                   const T numeric_null_sentinel,
                                   std::vector<std::mutex>& spatial_output_mutexes);

// clang-format off
/*
  UDTF: tf_rf_prop_max_signal__cpu_template(TableFunctionManager, 
   Cursor<Column<S> rf_source_id, Column<T1> x, Column<T1> y, Column<Z1> z_meters, Column<T1> tx_power_watts,
   Column<T1> tx_freq_mhz, Column<T1> antenna_azimuth_degrees, Column<T1> antenna_downtilt_degrees, Column<TextEncodingDict> antenna_type> rf_sources, 
   Cursor<Column<T2> x, Column<T2> y, Column<Z2> ground_elevation_amsl_meters, Column<Z2> terrain_elevation_amsl_meters, Column<Z2> terrain_attenuation_dbm_per_meter> terrain_elevations, 
   Cursor<Column<TextEncodingDict> antenna_type, Column<T3> antenna_gain,
   Column<Array<T3>> antenna_horizontal_degrees, Column<Array<T3>> antenna_horizontal_attenuation,
   Column<Array<T3>> antenna_vertical_degrees, Column<Array<T3>> antenna_vertical_attenuation> antenna_patterns, 
   bool rf_source_z_is_relative_to_terrain | default=true,
   bool geographic_coords | default=true,
   double bin_dim_meters,
   double assumed_receiver_height_agl | default=2.0, 
   double max_ray_travel_meters | default=3000.0,
   int64_t initial_rays_per_source | default=360,
   double rays_per_bin_autosplit_threshold | default=1.5,
   double min_receiver_signal_strength_dbm | default=-120.0,
   double default_source_height_agl_meters | default=20.0, 
   double ray_step_bin_multiple | default=1.0,
   int64_t loop_grain_size | default=4) | filter_table_function_transpose=on -> 
   Column<T1> x, Column<T1> y, Column<Z1> elevation_amsl_meters, 
   Column <S> rf_source_id | input_id=args<0>, Column<T1> max_rf_signal_strength_dbm, 
   S=[int32_t, int64_t, TextEncodingDict], T1=[float, double], Z1=[float, double], T2=[float, double], Z2=[float, double], T3=[float, double]
 */
// clang-format on

template <typename S, typename T1, typename Z1, typename T2, typename Z2, typename T3>
TEMPLATE_NOINLINE int32_t tf_rf_prop_max_signal__cpu_template(
    TableFunctionManager& mgr,
    const Column<S>& rf_source_id,
    const Column<T1>& rf_source_x,
    const Column<T1>& rf_source_y,
    const Column<Z1>& rf_source_z,
    const Column<T1>& rf_source_power_watts,
    const Column<T1>& rf_source_freq_mhz,
    const Column<T1>& rf_source_antenna_azimuth_degrees,
    const Column<T1>& rf_source_antenna_downtilt_degrees,
    const Column<TextEncodingDict>& rf_source_antenna_type,
    const Column<T2>& terrain_x,
    const Column<T2>& terrain_y,
    const Column<Z2>& ground_z,
    const Column<Z2>& terrain_z,
    const Column<Z2>& terrain_attenuation_dbm_per_meter,
    const Column<TextEncodingDict>& antenna_type,
    const Column<T3>& antenna_gain,
    const Column<Array<T3>>& antenna_horizontal_degrees,
    const Column<Array<T3>>& antenna_horizontal_attenuation,
    const Column<Array<T3>>& antenna_vertical_degrees,
    const Column<Array<T3>>& antenna_vertical_attenuation,
    const bool rf_source_z_is_relative_to_terrain,
    const bool geographic_coords,
    const double bin_dim_meters,
    const double assumed_receiver_height_agl,
    const double max_ray_travel_meters,
    const int64_t initial_rays_per_source,
    const double rays_per_bin_autosplit_threshold,
    const double min_receiver_signal_strength_dbm,
    const double assumed_source_height_above_ground,
    const double ray_step_bin_multiple,
    const int64_t loop_grain_size,
    Column<T1>& out_x,
    Column<T1>& out_y,
    Column<Z1>& out_max_z,
    Column<S>& out_strongest_rf_source_id,
    Column<T1>& out_max_rf_signal_strength_dbm);

// clang-format off
/*
  UDTF: tf_rf_prop_max_signal__cpu_template(TableFunctionManager, 
   Cursor<Column<Array<S>> rf_source_id, Column<T1> x, Column<T1> y,
   Column<Z1> z_meters, Column<Array<T1>> tx_power_watts, Column<Array<T1>> tx_freq_mhz,
   Column<Array<T1>> antenna_azimuth_degrees, Column<Array<T1>> antenna_downtilt_degrees,
   Column<Array<TextEncodingDict>> antenna_type> rf_sources, 
   Cursor<Column<T2> x, Column<T2> y, Column<Z2> ground_elevation_amsl_meters, Column<Z2> terrain_elevation_amsl_meters, Column<Z2> terrain_attenuation_dbm_per_meter> terrain_elevations, 
   Cursor<Column<TextEncodingDict> antenna_type, Column<T3> antenna_gain,
   Column<Array<T3>> antenna_horizontal_degrees, Column<Array<T3>> antenna_horizontal_attenuation,
   Column<Array<T3>> antenna_vertical_degrees, Column<Array<T3>> vertical_attenuation> antenna_patterns, 
   bool rf_source_z_is_relative_to_terrain, bool geographic_coords, double bin_dim_meters, double assumed_receiver_height_agl,
   double max_ray_travel_meters, int64_t initial_rays_per_source, double rays_per_bin_autosplit_threshold,
   double min_receiver_signal_strength_dbm, double default_source_height_agl_meters, 
   double ray_step_bin_multiple, int64_t loop_grain_size) | filter_table_function_transpose=on -> 
   Column<T1> x, Column<T1> y, Column<Z1> elevation_amsl_meters, 
   Column <S> rf_source_id | input_id=args<0>, Column<T1> max_rf_signal_strength_dbm, 
   S=[int32_t, int64_t, TextEncodingDict], T1=[float, double], Z1=[float, double], T2=[float, double], Z2=[float, double], T3=[float, double]
 */
// clang-format on

template <typename S, typename T1, typename Z1, typename T2, typename Z2, typename T3>
TEMPLATE_NOINLINE int32_t tf_rf_prop_max_signal__cpu_template(
    TableFunctionManager& mgr,
    const Column<Array<S>>& rf_source_id,
    const Column<T1>& rf_source_x,
    const Column<T1>& rf_source_y,
    const Column<Z1>& rf_source_z,
    const Column<Array<T1>>& rf_source_power_watts,
    const Column<Array<T1>>& rf_source_freq_mhz,
    const Column<Array<T1>>& rf_source_antenna_azimuth_degrees,
    const Column<Array<T1>>& rf_source_antenna_downtilt_degrees,
    const Column<Array<TextEncodingDict>>& rf_source_antenna_type,
    const Column<T2>& terrain_x,
    const Column<T2>& terrain_y,
    const Column<Z2>& ground_z,
    const Column<Z2>& terrain_z,
    const Column<Z2>& terrain_attenuation_dbm_per_meter,
    const Column<TextEncodingDict>& antenna_type,
    const Column<T3>& antenna_gain,
    const Column<Array<T3>>& antenna_horizontal_degrees,
    const Column<Array<T3>>& antenna_horizontal_attenuation,
    const Column<Array<T3>>& antenna_vertical_degrees,
    const Column<Array<T3>>& antenna_vertical_attenuation,
    const bool rf_source_z_is_relative_to_terrain,
    const bool geographic_coords,
    const double bin_dim_meters,
    const double assumed_receiver_height_agl,
    const double max_ray_travel_meters,
    const int64_t initial_rays_per_source,
    const double rays_per_bin_autosplit_threshold,
    const double min_receiver_signal_strength_dbm,
    const double assumed_source_height_above_ground,
    const double ray_step_bin_multiple,
    const int64_t loop_grain_size,
    Column<T1>& out_x,
    Column<T1>& out_y,
    Column<Z1>& out_max_z,
    Column<S>& out_strongest_rf_source_id,
    Column<T1>& out_max_rf_signal_strength_dbm);

// clang-format off
/*
  UDTF: tf_rf_prop_max_signal__cpu_template(TableFunctionManager, 
   Cursor<Column<S> rf_source_id, Column<T1> x, Column<T1> y, Column<Z1> z_meters, Column<T1> tx_power_watts,
   Column<T1> tx_freq_mhz, Column<T1> antenna_azimuth_degrees, Column<T1> antenna_downtilt_degrees, Column<TextEncodingDict> antenna_type> rf_sources, 
   Cursor<Column<T2> x, Column<T2> y, Column<Z2> elevation_amsl_meters> terrain_elevations, 
   Cursor<Column<TextEncodingDict> antenna_type, Column<T3> antenna_gain,
   Column<Array<T3>> antenna_horizontal_degrees, Column<Array<T3>> antenna_horizontal_attenuation,
   Column<Array<T3>> antenna_vertical_degrees, Column<Array<T3>> antenna_vertical_attenuation> antenna_patterns, 
   bool rf_source_z_is_relative_to_terrain | default = true,
   bool geographic_coords | default = true,
   double bin_dim_meters,
   double assumed_receiver_height_agl | default = 2.0, 
   double max_ray_travel_meters | default = 3000.0,
   int64_t initial_rays_per_source | default = 360,
   double rays_per_bin_autosplit_threshold | default = 1.5,
   double min_receiver_signal_strength_dbm | default = -120.0,
   double default_source_height_agl_meters | default = 20.0, 
   double ray_step_bin_multiple | default = 1.0,
   int64_t loop_grain_size | default = 4) | filter_table_function_transpose=on -> 
   Column<T1> x, Column<T1> y, Column<Z1> elevation_amsl_meters, 
   Column <S> rf_source_id | input_id=args<0>, Column<T1> max_rf_signal_strength_dbm, 
   S=[int32_t, int64_t, TextEncodingDict], T1=[float, double], Z1=[float, double], T2=[float, double], Z2=[float, double], T3=[float, double]
 */
// clang-format on

template <typename S, typename T1, typename Z1, typename T2, typename Z2, typename T3>
TEMPLATE_NOINLINE int32_t tf_rf_prop_max_signal__cpu_template(
    TableFunctionManager& mgr,
    const Column<S>& rf_source_id,
    const Column<T1>& rf_source_x,
    const Column<T1>& rf_source_y,
    const Column<Z1>& rf_source_z,
    const Column<T1>& rf_source_power_watts,
    const Column<T1>& rf_source_freq_mhz,
    const Column<T1>& rf_source_antenna_azimuth_degrees,
    const Column<T1>& rf_source_antenna_downtilt_degrees,
    const Column<TextEncodingDict>& rf_source_antenna_type,
    const Column<T2>& terrain_x,
    const Column<T2>& terrain_y,
    const Column<Z2>& terrain_z,
    const Column<TextEncodingDict>& antenna_type,
    const Column<T3>& antenna_gain,
    const Column<Array<T3>>& antenna_horizontal_degrees,
    const Column<Array<T3>>& antenna_horizontal_attenuation,
    const Column<Array<T3>>& antenna_vertical_degrees,
    const Column<Array<T3>>& antenna_vertical_attenuation,
    const bool rf_source_z_is_relative_to_terrain,
    const bool geographic_coords,
    const double bin_dim_meters,
    const double assumed_receiver_height_agl,
    const double max_ray_travel_meters,
    const int64_t initial_rays_per_source,
    const double rays_per_bin_autosplit_threshold,
    const double min_receiver_signal_strength_dbm,
    const double assumed_source_height_above_ground,
    const double ray_step_bin_multiple,
    const int64_t loop_grain_size,
    Column<T1>& out_x,
    Column<T1>& out_y,
    Column<Z1>& out_max_z,
    Column<S>& out_strongest_rf_source_id,
    Column<T1>& out_max_rf_signal_strength_dbm);

// clang-format off
/*
  UDTF: tf_rf_prop_max_signal__cpu_template(TableFunctionManager, 
   Cursor<Column<Array<S>> rf_source_id, Column<T1> x, Column<T1> y,
   Column<Z1> z_meters, Column<Array<T1>> tx_power_watts, Column<Array<T1>> tx_freq_mhz,
   Column<Array<T1>> antenna_azimuth_degrees, Column<Array<T1>> antenna_downtilt_degrees,
   Column<Array<TextEncodingDict>> antenna_type> rf_sources, 
   Cursor<Column<T2> x, Column<T2> y, Column<Z2> elevation_amsl_meters> terrain_elevations, 
   Cursor<Column<TextEncodingDict> antenna_type, Column<T3> antenna_gain,
   Column<Array<T3>> antenna_horizontal_degrees, Column<Array<T3>> antenna_horizontal_attenuation,
   Column<Array<T3>> antenna_vertical_degrees, Column<Array<T3>> vertical_attenuation> antenna_patterns, 
   bool rf_source_z_is_relative_to_terrain | default = true,
   bool geographic_coords | default = true,
   double bin_dim_meters,
   double assumed_receiver_height_agl | default = 2.0,
   double max_ray_travel_meters | default = 3000.0,
   int64_t initial_rays_per_source | default = 360,
   double rays_per_bin_autosplit_threshold | default = 1.5,
   double min_receiver_signal_strength_dbm | default = -120.0,
   double default_source_height_agl_meters | default = 20.0, 
   double ray_step_bin_multiple | default = 1.0,
   int64_t loop_grain_size | default = 4) | filter_table_function_transpose=on -> 
   Column<T1> x, Column<T1> y, Column<Z1> elevation_amsl_meters, 
   Column <S> rf_source_id | input_id=args<0>, Column<T1> max_rf_signal_strength_dbm, 
   S=[int32_t, int64_t, TextEncodingDict], T1=[float, double], Z1=[float, double], T2=[float, double], Z2=[float, double], T3=[float, double]
 */
// clang-format on

template <typename S, typename T1, typename Z1, typename T2, typename Z2, typename T3>
TEMPLATE_NOINLINE int32_t tf_rf_prop_max_signal__cpu_template(
    TableFunctionManager& mgr,
    const Column<Array<S>>& rf_source_id,
    const Column<T1>& rf_source_x,
    const Column<T1>& rf_source_y,
    const Column<Z1>& rf_source_z,
    const Column<Array<T1>>& rf_source_power_watts,
    const Column<Array<T1>>& rf_source_freq_mhz,
    const Column<Array<T1>>& rf_source_antenna_azimuth_degrees,
    const Column<Array<T1>>& rf_source_antenna_downtilt_degrees,
    const Column<Array<TextEncodingDict>>& rf_source_antenna_type,
    const Column<T2>& terrain_x,
    const Column<T2>& terrain_y,
    const Column<Z2>& terrain_z,
    const Column<TextEncodingDict>& antenna_type,
    const Column<T3>& antenna_gain,
    const Column<Array<T3>>& antenna_horizontal_degrees,
    const Column<Array<T3>>& antenna_horizontal_attenuation,
    const Column<Array<T3>>& antenna_vertical_degrees,
    const Column<Array<T3>>& antenna_vertical_attenuation,
    const bool rf_source_z_is_relative_to_terrain,
    const bool geographic_coords,
    const double bin_dim_meters,
    const double assumed_receiver_height_agl,
    const double max_ray_travel_meters,
    const int64_t initial_rays_per_source,
    const double rays_per_bin_autosplit_threshold,
    const double min_receiver_signal_strength_dbm,
    const double assumed_source_height_above_ground,
    const double ray_step_bin_multiple,
    const int64_t loop_grain_size,
    Column<T1>& out_x,
    Column<T1>& out_y,
    Column<Z1>& out_max_z,
    Column<S>& out_strongest_rf_source_id,
    Column<T1>& out_max_rf_signal_strength_dbm);

// clang-format off
/*
  UDTF: tf_rf_prop_max_signal__cpu_template(TableFunctionManager, 
   Cursor<Column<S> rf_source_id, Column<T1> x, Column<T1> y, Column<Z1> z_meters, Column<T1> tx_power_watts,
   Column<T1> tx_freq_mhz> rf_sources, 
   Cursor<Column<T2> x, Column<T2> y, Column<Z2> elevation_amsl_meters> terrain_elevations, 
   bool rf_source_z_is_relative_to_terrain | default = true,
   bool geographic_coords | default = true,
   double bin_dim_meters,
   double max_ray_travel_meters | default = 3000.0,
   int64_t initial_rays_per_source | default = 360,
   double rays_per_bin_autosplit_threshold | default = 1.0,
   double min_receiver_signal_strength_dbm | default = -120.0,
   double default_source_height_agl_meters | default = 20.0, 
   double ray_step_bin_multiple | default = 1.0,
   int64_t loop_grain_size | default = 4) | filter_table_function_transpose=on -> 
   Column<T1> x, Column<T1> y, Column<Z1> elevation_amsl_meters, 
   Column <S> rf_source_id | input_id=args<0>, Column<T1> max_rf_signal_strength_dbm, 
   S=[int32_t, int64_t, TextEncodingDict], T1=[float, double], Z1=[float, double], T2=[float, double], Z2=[float, double]
 */
// clang-format on

template <typename S, typename T1, typename Z1, typename T2, typename Z2>
TEMPLATE_NOINLINE int32_t
tf_rf_prop_max_signal__cpu_template(TableFunctionManager& mgr,
                                    const Column<S>& rf_source_id,
                                    const Column<T1>& rf_source_x,
                                    const Column<T1>& rf_source_y,
                                    const Column<Z1>& rf_source_z,
                                    const Column<T1>& rf_source_power_watts,
                                    const Column<T1>& rf_source_freq_mhz,
                                    const Column<T2>& terrain_x,
                                    const Column<T2>& terrain_y,
                                    const Column<Z2>& terrain_z,
                                    const bool rf_source_z_is_relative_to_terrain,
                                    const bool geographic_coords,
                                    const double bin_dim_meters,
                                    const double max_ray_travel_meters,
                                    const int64_t initial_rays_per_source,
                                    const double rays_per_bin_autosplit_threshold,
                                    const double min_receiver_signal_strength_dbm,
                                    const double assumed_source_height_above_ground,
                                    const double ray_step_bin_multiple,
                                    const int64_t loop_grain_size,
                                    Column<T1>& out_x,
                                    Column<T1>& out_y,
                                    Column<Z1>& out_max_z,
                                    Column<S>& out_strongest_rf_source_id,
                                    Column<T1>& out_max_rf_signal_strength_dbm);

// clang-format off
/*
  UDTF: tf_rf_prop_max_signal__cpu_template(TableFunctionManager, 
   Cursor<Column<S> rf_source_id, Column<T1> x, Column<T1> y, Column<Z1> z_meters> rf_sources, 
   bool rf_source_z_is_relative_to_terrain | default = true, double rf_source_signal_strength_dbm,
   double rf_source_signal_frequency_mhz | default = 3900.0,
   Cursor<Column<T2> x, Column<T2> y, Column<Z2> elevation_amsl_meters> terrain_elevations, 
   bool geographic_coords | default = true,
   double bin_dim_meters,
   double max_ray_travel_meters | default = 3000.0,
   int64_t num_rays_per_source | default = 360, 
   double min_receiver_signal_strength_dbm | default = -120.0,
   double default_source_height_agl_meters | default = 20.0, 
   double ray_step_bin_multiple | default = 1.0,
   int64_t loop_grain_size | default = 4) | filter_table_function_transpose=on -> 
   Column<T1> x, Column<T1> y, Column<Z1> elevation_amsl_meters, 
   Column <S> rf_source_id | input_id=args<0>, Column<T1> max_rf_signal_strength_dbm, 
   S=[int32_t, int64_t, TextEncodingDict], T1=[float, double], Z1=[float, double], T2=[float, double], Z2=[float, double]
 */
// clang-format on

template <typename S, typename T1, typename Z1, typename T2, typename Z2>
TEMPLATE_NOINLINE int32_t
tf_rf_prop_max_signal__cpu_template(TableFunctionManager& mgr,
                                    const Column<S>& rf_source_id,
                                    const Column<T1>& rf_source_x,
                                    const Column<T1>& rf_source_y,
                                    const Column<Z1>& rf_source_z,
                                    const bool rf_source_z_is_relative_to_terrain,
                                    const double rf_source_signal_strength_dbm,
                                    const double rf_source_signal_frequency_mhz,
                                    const Column<T2>& terrain_x,
                                    const Column<T2>& terrain_y,
                                    const Column<Z2>& terrain_z,
                                    const bool geographic_coords,
                                    const double bin_dim_meters,
                                    const double max_ray_travel_meters,
                                    const int64_t num_rays_per_source,
                                    const double min_receiver_signal_strength_dbm,
                                    const double assumed_source_height_above_ground,
                                    const double ray_step_bin_multiple,
                                    const int64_t loop_grain_size,
                                    Column<T1>& out_x,
                                    Column<T1>& out_y,
                                    Column<Z1>& out_max_z,
                                    Column<S>& out_strongest_rf_source_id,
                                    Column<T1>& out_max_rf_signal_strength_dbm);

// clang-format off
/*
  UDTF: tf_rf_prop_max_signal__cpu_template(TableFunctionManager,
  Cursor<Column<S> rf_source_id, Column<T1> x, Column<T1> y, Column<Z1> z_meters> rf_sources,
  bool rf_source_z_is_relative_to_terrain | default = true, double rf_source_signal_strength_dbm,
  double rf_source_signal_frequency_mhz,
  Cursor<Column<T2> x, Column<T2> y, Column<Z2> elevation_amsl_meters> terrain_elevations,
  double bin_dim_meters,
  double max_ray_travel_meters | default = 3000.0,
  int64_t num_rays_per_source | default = 360,
  double min_receiver_signal_strength_dbm | default = -120.0) | filter_table_function_transpose=on ->
  Column<T1> x, Column<T1> y, Column<Z1> elevation_amsl_meters,
  Column <S> rf_source_id | input_id=args<0>, Column<T1> max_rf_signal_strength_dbm,
  S=[int32_t, int64_t, TextEncodingDict], T1=[float, double], Z1=[float, double], T2=[float, double], Z2=[float, double]
 */
// clang-format on

template <typename S, typename T1, typename Z1, typename T2, typename Z2>
TEMPLATE_NOINLINE int32_t
tf_rf_prop_max_signal__cpu_template(TableFunctionManager& mgr,
                                    const Column<S>& rf_source_id,
                                    const Column<T1>& rf_source_x,
                                    const Column<T1>& rf_source_y,
                                    const Column<Z1>& rf_source_z,
                                    const bool rf_source_z_is_relative_to_terrain,
                                    const double rf_source_signal_strength_dbm,
                                    const double rf_source_signal_frequency_mhz,
                                    const Column<T2>& terrain_x,
                                    const Column<T2>& terrain_y,
                                    const Column<Z2>& terrain_z,
                                    const double bin_dim_meters,
                                    const double max_ray_travel_meters,
                                    const int64_t num_rays_per_source,
                                    const double min_receiver_signal_strength_dbm,
                                    Column<T1>& out_x,
                                    Column<T1>& out_y,
                                    Column<Z1>& out_max_z,
                                    Column<S>& out_strongest_rf_source_id,
                                    Column<T1>& out_max_rf_signal_strength_dbm);

template <typename S, typename T, typename Z>
int64_t rf_prop_impl(const S source_id,
                     const int64_t source_x_bin,
                     const int64_t source_y_bin,
                     const Z source_z,
                     const int64_t num_rays,
                     const T max_ray_travel_meters,
                     const T ray_step_in_bins,
                     const T assumed_source_height_above_ground,
                     const GeoRaster<T, Z>& geo_raster,
                     const RasterOffsets<T>& raster_offsets,
                     std::vector<T>& local_min_squared_distances,
                     std::vector<Z>& local_z);

template <typename S,
          typename T,
          typename Z,
          typename VecI,
          typename VecS,
          typename VecT,
          typename VecZ>
void write_rf_output(const S source_id,
                     const int64_t source_x_bin,
                     const int64_t source_y_bin,
                     const Z source_z,
                     const double source_signal_strength_dbm,
                     const double signal_frequency_mhz,
                     std::vector<T>& local_min_squared_distances,
                     std::vector<Z>& local_z,
                     const GeoRaster<T, Z>& geo_raster,
                     const RasterOffsets<T>& raster_offsets,
                     const int64_t start_output_slot,
                     VecI& out_grid_cell_id,
                     VecT& out_x,
                     VecT& out_y,
                     VecZ& out_max_z,
                     VecS& out_rf_source_id,
                     VecT& out_rf_signal_strength_dbm,
                     VecT& out_rf_signal_z_angle_degrees,
                     VecT& out_rf_source_distance_meters);

template <typename VecTypeI, typename VecTypeS, typename VecTypeT>
std::vector<int64_t> filter_top_k_sources_by_grid_cell(
    const VecTypeI& out_grid_cell_id,
    const VecTypeS& out_source_id,
    const VecTypeT& out_signal_strength,
    const size_t num_valid_entries,
    const int64_t top_k_sources_per_terrain_bin);

template <typename T>
void project_filtered_column(Column<T>& data_col,
                             const std::vector<int64_t>& output_row_idxs);

// clang-format off
/*
  UDTF: tf_rf_prop__cpu_template(TableFunctionManager,
  Cursor<Column<S> rf_source_id, Column<T1> x, Column<T1> y, Column<Z1> repeater_height_meters> rf_sources,
  bool rf_source_z_is_relative_to_terrain | default = true, double rf_source_signal_strength_dbm,
  double rf_source_signal_frequency_mhz | default = 3900.0,
  Cursor<Column<T2> x, Column<T2> y, Column<Z2> elevation_amsl_meters> terrain_elevations,
  bool geographic_coords | default = true,
  double bin_dim_meters,
  int64_t strongest_k_sources_per_terrain_bin,
  double max_ray_travel_meters | default = 3000.0,
  int64_t num_rays_per_source | default = 1440,
  double min_receiver_signal_strength_dbm | default = -120.0,
  double default_source_height_agl_meters | default = 20.0,
  double ray_step_bin_multiple | default = 1.0,
  int64_t loop_grain_size | default=64) | filter_table_function_transpose=on ->
  Column<int32_t> terrain_bin_id, Column<T1> x, Column<T1> y, Column<Z1> elevation_amsl_meters,
  Column<S> rf_source_id | input_id=args<0>, Column<T1> rf_signal_strength_dbm,
  Column<T1> rf_signal_z_angle_degrees, Column<T1> rf_source_distance_meters,
  S=[int32_t, int64_t, TextEncodingDict], T1=[float, double], Z1=[float, double], T2=[float, double], Z2=[float, double]
 */
// clang-format on

template <typename S, typename T1, typename Z1, typename T2, typename Z2>
TEMPLATE_NOINLINE int32_t
tf_rf_prop__cpu_template(TableFunctionManager& mgr,
                         const Column<S>& rf_source_id,
                         const Column<T1>& rf_source_x,
                         const Column<T1>& rf_source_y,
                         const Column<Z1>& rf_source_z,
                         const bool rf_source_z_is_relative_to_terrain,
                         const double rf_source_signal_strength_dbm,
                         const double rf_source_signal_frequency_mhz,
                         const Column<T2>& terrain_x,
                         const Column<T2>& terrain_y,
                         const Column<Z2>& terrain_z,
                         const bool geographic_coords,
                         const double bin_dim_meters,
                         const int64_t num_top_sources_per_terrain_bin,
                         const double max_ray_travel_meters,
                         const int64_t num_rays_per_source,
                         const double min_receiver_signal_strength_dbm,
                         const double assumed_source_height_above_ground,
                         const double ray_step_bin_multiple,
                         const int64_t loop_grain_size,
                         Column<int32_t>& out_terrain_bin_id,
                         Column<T1>& out_x,
                         Column<T1>& out_y,
                         Column<Z1>& out_max_z,
                         Column<S>& out_rf_source_id,
                         Column<T1>& out_rf_signal_strength_dbm,
                         Column<T1>& out_rf_signal_z_angle_degrees,
                         Column<T1>& out_rf_source_distance_meters);

// clang-format off
/*
  UDTF: tf_rf_prop__cpu_template(TableFunctionManager,
  Cursor<Column<S> rf_source_id, Column<T1> x, Column<T1> y, Column<Z1> repeater_height_meters> rf_sources,
  bool rf_source_z_is_relative_to_terrain | default = true, double rf_source_signal_strength_dbm,
  double rf_source_signal_frequency_mhz,
  Cursor<Column<T2> x, Column<T2> y, Column<Z2> elevation_amsl_meters> terrain_elevations,
  double bin_dim_meters,
  int64_t num_top_sources_per_terrain_bin,
  double max_ray_travel_meters | default = 3000.0, 
  int64_t num_rays_per_source | default = 1440,
  double min_receiver_signal_strength_dbm | default = -120.0) | filter_table_function_transpose=on ->
  Column<int32_t> terrain_bin_id, Column<T1> x, Column<T1> y, Column<Z1> elevation_amsl_meters,
  Column<S> rf_source_id | input_id=args<0>, Column<T1> rf_signal_strength_dbm,
  Column<T1> rf_signal_z_angle_degrees, Column<T1> rf_source_distance_meters,
  S=[int32_t, int64_t, TextEncodingDict], T1=[float, double], Z1=[float, double], T2=[float, double], Z2=[float, double]
 */
// clang-format on

template <typename S, typename T1, typename Z1, typename T2, typename Z2>
TEMPLATE_NOINLINE int32_t
tf_rf_prop__cpu_template(TableFunctionManager& mgr,
                         const Column<S>& rf_source_id,
                         const Column<T1>& rf_source_x,
                         const Column<T1>& rf_source_y,
                         const Column<Z1>& rf_source_z,
                         const bool rf_source_z_is_relative_to_terrain,
                         const double rf_source_signal_strength_dbm,
                         const double rf_source_signal_frequency_mhz,
                         const Column<T2>& terrain_x,
                         const Column<T2>& terrain_y,
                         const Column<Z2>& terrain_z,
                         const double bin_dim_meters,
                         const int64_t num_top_sources_per_terrain_bin,
                         const double max_ray_travel_meters,
                         const int64_t num_rays_per_source,
                         const double min_receiver_signal_strength_dbm,
                         Column<int32_t>& out_grid_cell_id,
                         Column<T1>& out_x,
                         Column<T1>& out_y,
                         Column<Z1>& out_max_z,
                         Column<S>& out_rf_source_id,
                         Column<T1>& out_rf_signal_strength_dbm,
                         Column<T1>& out_rf_signal_z_angle_degrees,
                         Column<T1>& out_rf_source_distance_meters);

#include "RFPropTableFunctions.cpp"

#endif  // __CUDACC__
#endif  // HAVE_RF_PROP_TFS
