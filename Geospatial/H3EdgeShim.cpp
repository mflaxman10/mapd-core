/*
 * SPDX-FileCopyrightText: Copyright (c) 2025-2026, NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "Geospatial/H3EdgeShim.h"
#include "Shared/misc.h"

#include <h3/h3api.h>

namespace Geospatial {

int64_t H3_GetUnidirectionalEdge(const int64_t origin_in,
                                 const int64_t destination_in) {
  auto const origin = shared::reinterpret_bits<H3Index>(origin_in);
  auto const destination = shared::reinterpret_bits<H3Index>(destination_in);
  if (origin == H3_NULL || destination == H3_NULL) {
    return shared::reinterpret_bits<int64_t>(H3_NULL);
  }
  H3Index edge{};
  // cellsToDirectedEdge fails with E_NOT_NEIGHBORS for non-neighbor pairs;
  // mirror the v3 h3lib contract by returning H3_NULL in that case.
  if (cellsToDirectedEdge(origin, destination, &edge) != E_SUCCESS) {
    return shared::reinterpret_bits<int64_t>(H3_NULL);
  }
  return shared::reinterpret_bits<int64_t>(edge);
}

bool H3_UnidirectionalEdgeIsValid(const int64_t edge_in) {
  auto const edge = shared::reinterpret_bits<H3Index>(edge_in);
  if (edge == H3_NULL) {
    return false;
  }
  return (isValidDirectedEdge(edge) != 0);
}

int64_t H3_EdgeToOrigin(const int64_t edge_in) {
  auto const edge = shared::reinterpret_bits<H3Index>(edge_in);
  if (edge == H3_NULL) {
    return shared::reinterpret_bits<int64_t>(H3_NULL);
  }
  H3Index origin{};
  if (getDirectedEdgeOrigin(edge, &origin) != E_SUCCESS) {
    return shared::reinterpret_bits<int64_t>(H3_NULL);
  }
  return shared::reinterpret_bits<int64_t>(origin);
}

int64_t H3_EdgeToDestination(const int64_t edge_in) {
  auto const edge = shared::reinterpret_bits<H3Index>(edge_in);
  if (edge == H3_NULL) {
    return shared::reinterpret_bits<int64_t>(H3_NULL);
  }
  H3Index destination{};
  if (getDirectedEdgeDestination(edge, &destination) != E_SUCCESS) {
    return shared::reinterpret_bits<int64_t>(H3_NULL);
  }
  return shared::reinterpret_bits<int64_t>(destination);
}

std::vector<int64_t> H3_CellToEdges(const int64_t cell_in) {
  auto const cell = shared::reinterpret_bits<H3Index>(cell_in);
  if (cell == H3_NULL) {
    return {};
  }
  std::vector<H3Index> edges(6, H3_NULL);
  if (originToDirectedEdges(cell, edges.data()) != E_SUCCESS) {
    return {};
  }
  std::vector<int64_t> edge_indexes(6);
  for (int i = 0; i < 6; i++) {
    edge_indexes[i] = shared::reinterpret_bits<int64_t>(edges[i]);
  }
  return edge_indexes;
}

}  // namespace Geospatial
