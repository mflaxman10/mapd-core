/*
 * SPDX-FileCopyrightText: Copyright (c) 2026, NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 */

/*
  H3 expansion set-valued table functions, round 2 (v4 H3 SDK API).

    SELECT * FROM TABLE(tf_h3_line(622236750436974591, 622236750436229119));
    SELECT * FROM TABLE(tf_h3_hex_ring(622236750436974591, 2));
    SELECT * FROM TABLE(tf_h3_res0_cells());
    SELECT * FROM TABLE(tf_h3_pentagons(9));
    SELECT * FROM TABLE(tf_h3_cell_to_vertexes(622236750436974591));
    SELECT * FROM TABLE(tf_h3_cell_to_center_child(622236750436974591, 10));

  All outputs are plain int64 columns — no geo typing, no flatbuffer exposure.
  The server links uber h3 v4.2.0 (scripts/common-functions.sh H3_VERSION),
  whose API differs substantially from v3: error-code returns instead of
  void/zero, gridPathCells instead of h3Line, gridRingUnsafe instead of
  hexRing, getRes0Cells/res0CellCount, getPentagons/pentagonCount,
  cellToCenterChild/cellToVertexes with out-params.
*/

#pragma once

#include "../../heavydbTypes.h"

#ifndef __CUDACC__

#define GeoPolygon H3GeoPolygon
#define GeoMultiPolygon H3GeoMultiPolygon
#include <h3/h3api.h>
#undef GeoPolygon
#undef GeoMultiPolygon
#include <vector>

// clang-format off
/*
  UDTF: tf_h3_line__cpu_template(TableFunctionManager,
  int64_t origin, int64_t destination) -> Column<int64_t> cell

  Grid path cells between two cells, inclusive of both endpoints. Both cells
  must be valid and at the same resolution. h3 v4 gridPathCellsSize /
  gridPathCells return a nonzero error code when the line cannot be computed
  (e.g. pentagon distortion); that surfaces as a controlled error message.
*/
// clang-format on
static __attribute__((unused)) TEMPLATE_NOINLINE int32_t tf_h3_line__cpu_template(
    TableFunctionManager& mgr,
    int64_t origin,
    int64_t destination,
    Column<int64_t>& cell) {
  if (!isValidCell(static_cast<H3Index>(origin))) {
    return mgr.ERROR_MESSAGE("tf_h3_line: invalid origin h3 cell");
  }
  if (!isValidCell(static_cast<H3Index>(destination))) {
    return mgr.ERROR_MESSAGE("tf_h3_line: invalid destination h3 cell");
  }
  if (getResolution(static_cast<H3Index>(origin)) !=
      getResolution(static_cast<H3Index>(destination))) {
    return mgr.ERROR_MESSAGE("tf_h3_line: origin and destination resolutions differ");
  }
  int64_t sz = 0;
  if (gridPathCellsSize(static_cast<H3Index>(origin),
                        static_cast<H3Index>(destination), &sz) != E_SUCCESS) {
    return mgr.ERROR_MESSAGE(
        "tf_h3_line: gridPathCellsSize failed (pentagon distortion?)");
  }
  constexpr int64_t max_line_cells = 10000000;
  if (sz > max_line_cells) {
    return mgr.ERROR_MESSAGE("tf_h3_line: line too long");
  }
  if (sz < 0) {
    return mgr.ERROR_MESSAGE("tf_h3_line: gridPathCellsSize returned negative size");
  }
  std::vector<H3Index> idx(sz, 0);
  if (gridPathCells(static_cast<H3Index>(origin),
                    static_cast<H3Index>(destination), idx.data()) != E_SUCCESS) {
    return mgr.ERROR_MESSAGE(
        "tf_h3_line: gridPathCells failed (pentagon distortion?)");
  }
  mgr.set_output_row_size(sz);
  for (int64_t i = 0; i < sz; ++i) {
    cell[i] = static_cast<int64_t>(idx[i]);
  }
  return sz;
}

// clang-format off
/*
  UDTF: tf_h3_hex_ring__cpu_template(TableFunctionManager,
  int64_t cell, int32_t k) -> Column<int64_t> out_cell

  Hollow ring at exactly grid distance k: 6k cells for k >= 1, and the origin
  cell itself for k = 0. h3 v4 gridRingUnsafe returns a nonzero error code
  when the ring crosses a pentagon; that surfaces as a controlled error
  message rather than partial output.
*/
// clang-format on
static __attribute__((unused)) TEMPLATE_NOINLINE int32_t tf_h3_hex_ring__cpu_template(
    TableFunctionManager& mgr,
    int64_t cell,
    int32_t k,
    Column<int64_t>& out_cell) {
  if (!isValidCell(static_cast<H3Index>(cell))) {
    return mgr.ERROR_MESSAGE("tf_h3_hex_ring: invalid h3 cell");
  }
  if (k < 0 || k > 1000) {
    return mgr.ERROR_MESSAGE("tf_h3_hex_ring: k out of range");
  }
  if (k == 0) {
    mgr.set_output_row_size(1);
    out_cell[0] = cell;
    return 1;
  }
  const int64_t sz = static_cast<int64_t>(6) * k;
  std::vector<H3Index> idx(sz, 0);
  if (gridRingUnsafe(static_cast<H3Index>(cell), k, idx.data()) != E_SUCCESS) {
    return mgr.ERROR_MESSAGE(
        "tf_h3_hex_ring: gridRingUnsafe failed (ring crosses a pentagon)");
  }
  mgr.set_output_row_size(sz);
  for (int64_t i = 0; i < sz; ++i) {
    out_cell[i] = static_cast<int64_t>(idx[i]);
  }
  return sz;
}

// clang-format off
/*
  UDTF: tf_h3_res0_cells__cpu_template(TableFunctionManager) ->
  Column<int64_t> cell

  The 122 resolution-0 base cells: 110 hexagons plus the 12 pentagons.
*/
// clang-format on
static __attribute__((unused)) TEMPLATE_NOINLINE int32_t tf_h3_res0_cells__cpu_template(
    TableFunctionManager& mgr,
    Column<int64_t>& cell) {
  const int64_t sz = res0CellCount();
  std::vector<H3Index> idx(sz, 0);
  if (getRes0Cells(idx.data()) != E_SUCCESS) {
    return mgr.ERROR_MESSAGE("tf_h3_res0_cells: getRes0Cells failed");
  }
  mgr.set_output_row_size(sz);
  for (int64_t i = 0; i < sz; ++i) {
    cell[i] = static_cast<int64_t>(idx[i]);
  }
  return sz;
}

// clang-format off
/*
  UDTF: tf_h3_pentagons__cpu_template(TableFunctionManager,
  int32_t res) -> Column<int64_t> cell

  The 12 pentagon cells at resolution res.
*/
// clang-format on
static __attribute__((unused)) TEMPLATE_NOINLINE int32_t tf_h3_pentagons__cpu_template(
    TableFunctionManager& mgr,
    int32_t res,
    Column<int64_t>& cell) {
  if (res < 0 || res > 15) {
    return mgr.ERROR_MESSAGE("tf_h3_pentagons: res out of range");
  }
  const int64_t sz = pentagonCount();
  std::vector<H3Index> idx(sz, 0);
  if (getPentagons(res, idx.data()) != E_SUCCESS) {
    return mgr.ERROR_MESSAGE("tf_h3_pentagons: getPentagons failed");
  }
  mgr.set_output_row_size(sz);
  for (int64_t i = 0; i < sz; ++i) {
    cell[i] = static_cast<int64_t>(idx[i]);
  }
  return sz;
}

// clang-format off
/*
  UDTF: tf_h3_cell_to_vertexes__cpu_template(TableFunctionManager,
  int64_t cell) -> Column<int64_t> vertex

  The cell's vertex H3 indexes: 6 rows for hexagons, 5 for pentagons. The
  output buffer is pre-zeroed and zero slots are dropped, so the pentagon's
  missing vertex never surfaces as a bogus row.
*/
// clang-format on
static __attribute__((unused)) TEMPLATE_NOINLINE int32_t tf_h3_cell_to_vertexes__cpu_template(
    TableFunctionManager& mgr,
    int64_t cell,
    Column<int64_t>& vertex) {
  if (!isValidCell(static_cast<H3Index>(cell))) {
    return mgr.ERROR_MESSAGE("tf_h3_cell_to_vertexes: invalid h3 cell");
  }
  constexpr int64_t max_vertexes = 6;
  std::vector<H3Index> idx(max_vertexes, 0);
  if (cellToVertexes(static_cast<H3Index>(cell), idx.data()) != E_SUCCESS) {
    return mgr.ERROR_MESSAGE("tf_h3_cell_to_vertexes: cellToVertexes failed");
  }
  int64_t n = 0;
  for (int64_t i = 0; i < max_vertexes; ++i) {
    if (idx[i] != 0) {
      idx[n++] = idx[i];
    }
  }
  mgr.set_output_row_size(n);
  for (int64_t i = 0; i < n; ++i) {
    vertex[i] = static_cast<int64_t>(idx[i]);
  }
  return n;
}

// clang-format off
/*
  UDTF: tf_h3_cell_to_center_child__cpu_template(TableFunctionManager,
  int64_t cell, int32_t res) -> Column<int64_t> child

  Trivial one-row expansion: the center child of cell at resolution res.
  Exposed as a table function for consistency with the expansion family.
*/
// clang-format on
static __attribute__((unused)) TEMPLATE_NOINLINE int32_t tf_h3_cell_to_center_child__cpu_template(
    TableFunctionManager& mgr,
    int64_t cell,
    int32_t res,
    Column<int64_t>& child) {
  if (!isValidCell(static_cast<H3Index>(cell))) {
    return mgr.ERROR_MESSAGE("tf_h3_cell_to_center_child: invalid h3 cell");
  }
  if (res < 0 || res > 15 || res < getResolution(static_cast<H3Index>(cell))) {
    return mgr.ERROR_MESSAGE(
        "tf_h3_cell_to_center_child: res must be >= cell resolution and <= 15");
  }
  H3Index out = 0;
  if (cellToCenterChild(static_cast<H3Index>(cell), res, &out) != E_SUCCESS) {
    return mgr.ERROR_MESSAGE("tf_h3_cell_to_center_child: cellToCenterChild failed");
  }
  mgr.set_output_row_size(1);
  child[0] = static_cast<int64_t>(out);
  return 1;
}

#endif  // __CUDACC__
