/*
 * SPDX-FileCopyrightText: Copyright (c) 2026, NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 */

/*
  H3 set-valued table functions (v4 H3 SDK API, libh3 linked into the server).

    SELECT * FROM TABLE(tf_h3_grid_disk(622236750436974591, 2));
    SELECT * FROM TABLE(tf_h3_cell_to_children(622236750436974591, 10));
    SELECT * FROM TABLE(tf_h3_polygon_to_cells(cursor(SELECT geom FROM perimeters), 9));
    SELECT * FROM TABLE(tf_h3_compact(cursor(SELECT cell FROM cells_tbl)));
    SELECT * FROM TABLE(tf_h3_uncompact(cursor(SELECT cell FROM compacted), 10));

  All outputs are plain int64/int32 columns — no geo typing, no flatbuffer
  exposure. Note: the vendored v3 h3lib at QueryEngine/DGGS/h3lib is a
  trimmed DGGS-only fork that does NOT export these functions; this header
  uses the externally linked v4 H3 SDK (<h3/h3api.h>), same as
  Geospatial/H3Shim.cpp. H3Index is uint64_t in the SDK; cell bit patterns
  always fit in int64_t so static_cast round-trips exactly.
*/

#pragma once

#include "../../heavydbTypes.h"

#ifndef __CUDACC__

// The v4 SDK typedefs GeoPolygon/GeoMultiPolygon in the global namespace,
// which collides with the heavydbTypes.h geo typedefs. Rename the SDK types
// for the duration of the include; the macro applies uniformly to the whole
// header text so struct fields and prototypes stay consistent.
#define GeoPolygon H3GeoPolygon
#define GeoMultiPolygon H3GeoMultiPolygon
#include <h3/h3api.h>
#undef GeoPolygon
#undef GeoMultiPolygon
#include <vector>

// clang-format off
/*
  UDTF: tf_h3_grid_disk__cpu_template(TableFunctionManager,
  int64_t cell, int32_t k) -> Column<int64_t> out_cell, Column<int32_t> dist

  gridDiskDistances expansion: all cells within grid distance k of the origin,
  with per-cell distance. Output rows = maxGridDiskSize(k) = 1 + 3k(k+1).
*/
// clang-format on
static __attribute__((unused)) TEMPLATE_NOINLINE int32_t tf_h3_grid_disk__cpu_template(
    TableFunctionManager& mgr,
    int64_t cell,
    int32_t k,
    Column<int64_t>& out_cell,
    Column<int32_t>& dist) {
  if (!isValidCell(static_cast<H3Index>(cell))) {
    return mgr.ERROR_MESSAGE("tf_h3_grid_disk: invalid h3 cell");
  }
  if (k < 0 || k > 1000) {
    return mgr.ERROR_MESSAGE("tf_h3_grid_disk: k out of range");
  }
  int64_t sz = 0;
  if (maxGridDiskSize(k, &sz) != E_SUCCESS) {
    return mgr.ERROR_MESSAGE("tf_h3_grid_disk: maxGridDiskSize failed");
  }
  std::vector<H3Index> idx(sz, 0);
  std::vector<int> dd(sz, 0);
  if (gridDiskDistances(static_cast<H3Index>(cell), k, idx.data(), dd.data()) !=
      E_SUCCESS) {
    return mgr.ERROR_MESSAGE("tf_h3_grid_disk: gridDiskDistances failed");
  }
  mgr.set_output_row_size(sz);
  for (int64_t i = 0; i < sz; ++i) {
    out_cell[i] = static_cast<int64_t>(idx[i]);
    dist[i] = dd[i];
  }
  return sz;
}

// clang-format off
/*
  UDTF: tf_h3_cell_to_children__cpu_template(TableFunctionManager,
  int64_t cell, int32_t res) -> Column<int64_t> child
*/
// clang-format on
static __attribute__((unused)) TEMPLATE_NOINLINE int32_t tf_h3_cell_to_children__cpu_template(
    TableFunctionManager& mgr,
    int64_t cell,
    int32_t res,
    Column<int64_t>& child) {
  const auto h = static_cast<H3Index>(cell);
  if (!isValidCell(h)) {
    return mgr.ERROR_MESSAGE("tf_h3_cell_to_children: invalid h3 cell");
  }
  if (res < 0 || res > 15 || res < getResolution(h)) {
    return mgr.ERROR_MESSAGE(
        "tf_h3_cell_to_children: res must be >= cell resolution and <= 15");
  }
  int64_t sz = 0;
  if (cellToChildrenSize(h, res, &sz) != E_SUCCESS) {
    return mgr.ERROR_MESSAGE("tf_h3_cell_to_children: cellToChildrenSize failed");
  }
  if (sz > 100000000) {
    return mgr.ERROR_MESSAGE("tf_h3_cell_to_children: fan-out too large");
  }
  std::vector<H3Index> idx(sz, 0);
  if (cellToChildren(h, res, idx.data()) != E_SUCCESS) {
    return mgr.ERROR_MESSAGE("tf_h3_cell_to_children: cellToChildren failed");
  }
  mgr.set_output_row_size(sz);
  for (int64_t i = 0; i < sz; ++i) {
    child[i] = static_cast<int64_t>(idx[i]);
  }
  return sz;
}

// clang-format off
/*
  UDTF: tf_h3_polygon_to_cells__cpu_template(TableFunctionManager,
  Cursor<Column<GeoPolygon> polys>, int32_t res) -> Column<int64_t> cell

  polygonToCells (center containment): cover of the first non-null polygon row
  at resolution res. Coords consumed as lon/lat degrees (heavydb planar
  convention), converted to radians for the SDK. First ring is the exterior
  loop, remaining rings are holes. No antimeridian handling.
*/
// clang-format on
static __attribute__((unused)) TEMPLATE_NOINLINE int32_t tf_h3_polygon_to_cells__cpu_template(
    TableFunctionManager& mgr,
    const Column<GeoPolygon>& polys,
    int32_t res,
    Column<int64_t>& cell) {
  if (res < 0 || res > 15) {
    return mgr.ERROR_MESSAGE("tf_h3_polygon_to_cells: res out of range");
  }
  int64_t row = -1;
  for (int64_t i = 0; i < polys.size(); ++i) {
    if (!polys.isNull(i)) {
      row = i;
      break;
    }
  }
  if (row < 0) {
    return mgr.ERROR_MESSAGE("tf_h3_polygon_to_cells: no non-null polygon input");
  }
  // Geo::Polygon::toCoords() -> one flat [x0,y0,x1,y1,...] array per ring.
  std::vector<std::vector<double>> rings;
  try {
    rings = polys[row].toCoords();
  } catch (const std::exception& e) {
    return mgr.ERROR_MESSAGE(std::string("tf_h3_polygon_to_cells: toCoords failed: ") +
                             e.what());
  }
  if (rings.empty() || rings[0].size() < 6) {
    return mgr.ERROR_MESSAGE("tf_h3_polygon_to_cells: empty or degenerate polygon");
  }
  // Ring coordinate storage must outlive the polygonToCells call.
  std::vector<std::vector<LatLng>> loops;
  std::vector<GeoLoop> geo_loops;
  loops.reserve(rings.size());
  geo_loops.reserve(rings.size());
  for (const auto& ring : rings) {
    std::vector<LatLng> loop;
    const auto ncoords = ring.size() - (ring.size() % 2);
    loop.reserve(ncoords / 2);
    for (size_t j = 0; j + 1 < ring.size(); j += 2) {
      LatLng ll;
      ll.lat = degsToRads(ring[j + 1]);
      ll.lng = degsToRads(ring[j]);
      loop.push_back(ll);
    }
    loops.push_back(std::move(loop));
  }
  for (auto& loop : loops) {
    GeoLoop gl;
    gl.numVerts = static_cast<int>(loop.size());
    gl.verts = loop.data();
    geo_loops.push_back(gl);
  }
  H3GeoPolygon gp;
  gp.geoloop = geo_loops[0];
  gp.numHoles = static_cast<int>(geo_loops.size()) - 1;
  gp.holes = geo_loops.size() > 1 ? geo_loops.data() + 1 : nullptr;

  int64_t sz = 0;
  if (maxPolygonToCellsSize(&gp, res, 0, &sz) != E_SUCCESS) {
    return mgr.ERROR_MESSAGE("tf_h3_polygon_to_cells: maxPolygonToCellsSize failed");
  }
  if (sz > 50000000) {
    return mgr.ERROR_MESSAGE("tf_h3_polygon_to_cells: cover too large");
  }
  std::vector<H3Index> idx(sz, 0);
  if (polygonToCells(&gp, res, 0, idx.data()) != E_SUCCESS) {
    return mgr.ERROR_MESSAGE("tf_h3_polygon_to_cells: polygonToCells failed");
  }
  int64_t n = 0;
  for (int64_t i = 0; i < sz; ++i) {
    if (idx[i] != 0) {
      idx[n++] = idx[i];
    }
  }
  mgr.set_output_row_size(n);
  for (int64_t i = 0; i < n; ++i) {
    cell[i] = static_cast<int64_t>(idx[i]);
  }
  return n;
}

// clang-format off
/*
  UDTF: tf_h3_compact__cpu_template(TableFunctionManager,
  Cursor<Column<int64_t> cells>) -> Column<int64_t> out_cell

  Compaction of a mixed-resolution cell set. Null/zero entries are dropped.
  Output cardinality <= input cardinality.
*/
// clang-format on
static __attribute__((unused)) TEMPLATE_NOINLINE int32_t tf_h3_compact__cpu_template(
    TableFunctionManager& mgr,
    const Column<int64_t>& cells,
    Column<int64_t>& out_cell) {
  const int64_t n = cells.size();
  std::vector<H3Index> in;
  in.reserve(n);
  for (int64_t i = 0; i < n; ++i) {
    if (!cells.isNull(i) && cells[i] != 0) {
      in.push_back(static_cast<H3Index>(cells[i]));
    }
  }
  std::vector<H3Index> out(in.size(), 0);
  if (compactCells(in.data(), out.data(), static_cast<int64_t>(in.size())) !=
      E_SUCCESS) {
    return mgr.ERROR_MESSAGE("tf_h3_compact: compactCells failed (inconsistent set?)");
  }
  int64_t m = 0;
  for (size_t i = 0; i < out.size(); ++i) {
    if (out[i] != 0) {
      out[m++] = out[i];
    }
  }
  mgr.set_output_row_size(m);
  for (int64_t i = 0; i < m; ++i) {
    out_cell[i] = static_cast<int64_t>(out[i]);
  }
  return m;
}

// clang-format off
/*
  UDTF: tf_h3_uncompact__cpu_template(TableFunctionManager,
  Cursor<Column<int64_t> cells>, int32_t res) -> Column<int64_t> out_cell
*/
// clang-format on
static __attribute__((unused)) TEMPLATE_NOINLINE int32_t tf_h3_uncompact__cpu_template(
    TableFunctionManager& mgr,
    const Column<int64_t>& cells,
    int32_t res,
    Column<int64_t>& out_cell) {
  if (res < 0 || res > 15) {
    return mgr.ERROR_MESSAGE("tf_h3_uncompact: res out of range");
  }
  const int64_t n = cells.size();
  std::vector<H3Index> in;
  in.reserve(n);
  for (int64_t i = 0; i < n; ++i) {
    if (!cells.isNull(i) && cells[i] != 0) {
      in.push_back(static_cast<H3Index>(cells[i]));
    }
  }
  int64_t outsz = 0;
  if (uncompactCellsSize(in.data(), static_cast<int64_t>(in.size()), res, &outsz) !=
      E_SUCCESS) {
    return mgr.ERROR_MESSAGE("tf_h3_uncompact: uncompactCellsSize failed");
  }
  if (outsz > 100000000) {
    return mgr.ERROR_MESSAGE("tf_h3_uncompact: fan-out too large");
  }
  std::vector<H3Index> out(outsz, 0);
  if (uncompactCells(in.data(),
                     static_cast<int64_t>(in.size()),
                     out.data(),
                     outsz,
                     res) != E_SUCCESS) {
    return mgr.ERROR_MESSAGE("tf_h3_uncompact: uncompactCells failed");
  }
  int64_t m = 0;
  for (int64_t i = 0; i < outsz; ++i) {
    if (out[i] != 0) {
      out[m++] = out[i];
    }
  }
  mgr.set_output_row_size(m);
  for (int64_t i = 0; i < m; ++i) {
    out_cell[i] = static_cast<int64_t>(out[i]);
  }
  return m;
}

#endif  // __CUDACC__
