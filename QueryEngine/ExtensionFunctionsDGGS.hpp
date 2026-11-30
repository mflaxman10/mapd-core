/*
 * SPDX-FileCopyrightText: Copyright (c) 2026, NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * GPU-facing aliases for the header-only H3 indexing port. The implementation
 * is compiled into both CPU and CUDA runtimes; the _gpu_ suffix restricts
 * binding of these aliases to GPU execution while the H3 SDK-backed _cpu_
 * implementations remain available as correctness oracles.
 */

EXTENSION_NOINLINE int64_t H3_LonLatToCell__gpu_(double lon,
                                                 double lat,
                                                 int32_t resolution) {
  return geoToH3(lon, lat, resolution);
}

EXTENSION_NOINLINE int64_t H3_CellToParent__gpu_(int64_t cell, int32_t resolution) {
  return h3ToParent(cell, resolution);
}

EXTENSION_NOINLINE double H3_CellToLon__gpu_(int64_t cell) {
  return h3ToLon(cell);
}

EXTENSION_NOINLINE double H3_CellToLat__gpu_(int64_t cell) {
  return h3ToLat(cell);
}

//
// H3_CellXMin/XMax/YMin/YMax(BIGINT cell) -> DOUBLE
//
// Constructor-fused cell bounds: identical output to ST_XMin/... over
// H3_CellToBoundary_POLYGON(cell), without materializing geometry.
// Foundation for both view-level bounds columns and (later) translator
// fusion. Bit-exactness contract: the vertex math is the verbatim v3.7.1
// reference path shared with the constructor.
//

EXTENSION_NOINLINE double H3_CellXMin(int64_t cell) {
  double xmin, xmax, ymin, ymax;
  if (!h3CellBounds(cell, &xmin, &xmax, &ymin, &ymax)) {
    return inline_null_value<double>();
  }
  return xmin;
}

EXTENSION_NOINLINE double H3_CellXMax(int64_t cell) {
  double xmin, xmax, ymin, ymax;
  if (!h3CellBounds(cell, &xmin, &xmax, &ymin, &ymax)) {
    return inline_null_value<double>();
  }
  return xmax;
}

EXTENSION_NOINLINE double H3_CellYMin(int64_t cell) {
  double xmin, xmax, ymin, ymax;
  if (!h3CellBounds(cell, &xmin, &xmax, &ymin, &ymax)) {
    return inline_null_value<double>();
  }
  return ymin;
}

EXTENSION_NOINLINE double H3_CellYMax(int64_t cell) {
  double xmin, xmax, ymin, ymax;
  if (!h3CellBounds(cell, &xmin, &xmax, &ymin, &ymax)) {
    return inline_null_value<double>();
  }
  return ymax;
}
