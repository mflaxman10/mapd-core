/*
 * SPDX-FileCopyrightText: Copyright (c) 2025-2026, NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 */

/*
  H3 directed-edge set-valued table function.

    SELECT * FROM TABLE(tf_h3_cell_edges(622236750436974591));

  Output is a plain int64 column — no geo typing, no flatbuffer exposure.

  Implementation note: <h3/h3api.h> cannot be included here because its
  GeoPolygon/GeoMultiPolygon typedefs collide with the heavydb geo types in
  heavydbTypes.h. The h3lib calls are instead made through the CPU shims in
  Geospatial/H3Shim.h and Geospatial/H3EdgeShim.h (the Geospatial library is
  linked into the server binary, mirroring the GDAL table functions).
*/

#pragma once

#include "../../heavydbTypes.h"

#ifndef __CUDACC__

#include "Geospatial/H3EdgeShim.h"
#include "Geospatial/H3Shim.h"

#include <vector>

// clang-format off
/*
  UDTF: tf_h3_cell_edges__cpu_template(TableFunctionManager,
  int64_t cell) -> Column<int64_t> edge

  Directed-edge expansion: the 6 unidirectional edge indexes of a cell, in
  h3lib direction order. Exactly 6 rows are emitted per input cell; for
  pentagon cells the K-axes edge does not exist and its row is emitted as 0
  (H3_NULL), which H3_UnidirectionalEdgeIsValid(edge) reports as false.
*/
// clang-format on
static __attribute__((unused)) TEMPLATE_NOINLINE int32_t tf_h3_cell_edges__cpu_template(
    TableFunctionManager& mgr,
    int64_t cell,
    Column<int64_t>& edge) {
  if (!Geospatial::H3_IsValidCell(cell)) {
    return mgr.ERROR_MESSAGE("tf_h3_cell_edges: invalid h3 cell");
  }
  const auto edges = Geospatial::H3_CellToEdges(cell);
  if (edges.empty()) {
    return mgr.ERROR_MESSAGE("tf_h3_cell_edges: edge expansion failed");
  }
  const int64_t num_edges = static_cast<int64_t>(edges.size());
  mgr.set_output_row_size(num_edges);
  for (int64_t i = 0; i < num_edges; ++i) {
    edge[i] = edges[i];
  }
  return num_edges;
}

#endif  // __CUDACC__
