/*
 * SPDX-FileCopyrightText: Copyright (c) 2025-2026, NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstdint>
#include <vector>

namespace Geospatial {

// Directed (unidirectional) edge functions over the v4 H3 SDK.
//
// Edges and cells are passed in and out as int64 bit patterns of the SDK
// uint64 H3Index, matching the H3Shim cell conventions. H3_NULL (0) is the
// null sentinel throughout: null/invalid inputs yield H3_NULL outputs and
// non-neighbor origin/destination pairs yield H3_NULL edges.

int64_t H3_GetUnidirectionalEdge(const int64_t origin, const int64_t destination);

bool H3_UnidirectionalEdgeIsValid(const int64_t edge);

int64_t H3_EdgeToOrigin(const int64_t edge);

int64_t H3_EdgeToDestination(const int64_t edge);

// The 6 directed edges of a cell in h3lib direction order. For pentagons the
// first (K-axes) edge does not exist and is returned as H3_NULL in slot 0.
std::vector<int64_t> H3_CellToEdges(const int64_t cell);

}  // namespace Geospatial
