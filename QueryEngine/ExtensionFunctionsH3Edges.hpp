/*
 * SPDX-FileCopyrightText: Copyright (c) 2025-2026, NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "Geospatial/H3EdgeShim.h"
#include "Shared/misc.h"

#ifndef __CUDACC__

//
// H3_GetUnidirectionalEdge(BIGINT origin, BIGINT destination) -> BIGINT
//
// Returns the directed edge index from origin cell to destination cell,
// or H3_NULL (0) if the cells are not neighbors or either input is null.
//

EXTENSION_NOINLINE int64_t H3_GetUnidirectionalEdge__cpu_(RowFunctionManager& mgr,
                                                          int64_t origin,
                                                          int64_t destination) {
  return Geospatial::H3_GetUnidirectionalEdge(origin, destination);
}

//
// H3_UnidirectionalEdgeIsValid(BIGINT edge) -> BOOL
//

EXTENSION_NOINLINE bool H3_UnidirectionalEdgeIsValid__cpu_(RowFunctionManager& mgr,
                                                           int64_t edge) {
  return Geospatial::H3_UnidirectionalEdgeIsValid(edge);
}

//
// H3_EdgeToOrigin(BIGINT edge) -> BIGINT
//

EXTENSION_NOINLINE int64_t H3_EdgeToOrigin__cpu_(RowFunctionManager& mgr, int64_t edge) {
  return Geospatial::H3_EdgeToOrigin(edge);
}

//
// H3_EdgeToDestination(BIGINT edge) -> BIGINT
//

EXTENSION_NOINLINE int64_t H3_EdgeToDestination__cpu_(RowFunctionManager& mgr,
                                                      int64_t edge) {
  return Geospatial::H3_EdgeToDestination(edge);
}

//
// The one-to-six H3_CellToEdges expansion cannot be scalar; it is the table
// function tf_h3_cell_edges in TableFunctions/SystemFunctions/H3EdgeTableFunctions.hpp
//

#endif  // __CUDACC__
