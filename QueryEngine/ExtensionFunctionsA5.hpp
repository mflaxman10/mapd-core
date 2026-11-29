/*
 * SPDX-FileCopyrightText: Copyright (c) 2026, NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * Device-compatible A5 cell indexing functions.
 *
 * Cell ids are raw unsigned 64-bit A5 bit patterns returned as signed BIGINTs
 * by bit reinterpretation. SQL callers must not interpret the signed value
 * numerically; equality, grouping, and parent operations are stable under
 * this representation.
 */

#include "A5Device.hpp"

EXTENSION_NOINLINE int64_t A5_LonLatToCell(double lon, double lat, int32_t resolution) {
  if (lon == inline_null_value<double>() || lat == inline_null_value<double>() ||
      resolution < 0 || resolution > 30 || lat < -90.0 || lat > 90.0 ||
      !std::isfinite(lon) || !std::isfinite(lat)) {
    return inline_null_value<int64_t>();
  }
  const uint64_t cell = a5dev::a5_lonlat_to_cell(lon, lat, resolution);
  if (cell == a5dev::A5_INVALID_CELL) {
    return inline_null_value<int64_t>();
  }
  return a5dev::a5_cell_bits_as_i64(cell);
}

EXTENSION_NOINLINE int64_t A5_CellToParent(int64_t cell_in, int32_t resolution) {
  if (cell_in == inline_null_value<int64_t>() || resolution < 0 || resolution > 30) {
    return inline_null_value<int64_t>();
  }
  const uint64_t cell = a5dev::a5_i64_as_cell_bits(cell_in);
  const int cell_res = a5dev::a5_get_resolution(cell);
  if (resolution > cell_res) {
    return inline_null_value<int64_t>();
  }
  const uint64_t parent = a5dev::a5_cell_to_parent(cell, resolution);
  if (parent == a5dev::A5_INVALID_CELL) {
    return inline_null_value<int64_t>();
  }
  return a5dev::a5_cell_bits_as_i64(parent);
}

EXTENSION_NOINLINE int32_t A5_CellResolution(int64_t cell_in) {
  if (cell_in == inline_null_value<int64_t>()) {
    return inline_null_value<int32_t>();
  }
  return a5dev::a5_get_resolution(a5dev::a5_i64_as_cell_bits(cell_in));
}
