/*
 * SPDX-FileCopyrightText: Copyright (c) 2025-2026, NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "Geospatial/H3Shim.h"
#include "Shared/misc.h"

#ifndef __CUDACC__

//
// H3_PointToCell(POINT p) -> BIGINT
//

EXTENSION_NOINLINE int64_t H3_PointToCell__cpu_(RowFunctionManager& mgr,
                                                GeoPoint& p,
                                                int32_t resolution) {
  const int32_t psize = p.getSize();
  const int32_t ic = p.getCompression();
  const int32_t isr = p.getInputSrid();
  const int32_t osr = p.getOutputSrid();
  const double lon = ST_X_Point(p.ptr, psize, ic, isr, osr);
  const double lat = ST_Y_Point(p.ptr, psize, ic, isr, osr);
  return Geospatial::H3_LonLatToCell(lon, lat, resolution);
}

//
// H3_LonLatToCell(DOUBLE lon, DOUBLE lat) -> BIGINT
//

EXTENSION_NOINLINE int64_t H3_LonLatToCell__cpu_(RowFunctionManager& mgr,
                                                 double lon,
                                                 double lat,
                                                 int32_t resolution) {
  return Geospatial::H3_LonLatToCell(lon, lat, resolution);
}

//
// H3_CellToLon/Lat(BIGINT cell) -> DOUBLE
//

EXTENSION_NOINLINE double H3_CellToLon__cpu_(RowFunctionManager& mgr, int64_t cell) {
  return Geospatial::H3_CellToLonLat(cell).first;
}

EXTENSION_NOINLINE double H3_CellToLat__cpu_(RowFunctionManager& mgr, int64_t cell) {
  return Geospatial::H3_CellToLonLat(cell).second;
}

//
// H3_CellToString(BIGINT cell) -> TEXT
//

EXTENSION_NOINLINE TextEncodingNone
H3_CellToString_TEXT_NONE__cpu_(RowFunctionManager& mgr, int64_t cell) {
  auto const cell_string = Geospatial::H3_CellToString(cell);
  return TextEncodingNone(mgr, cell_string);
}

EXTENSION_NOINLINE TextEncodingDict H3_CellToString_TEXT__cpu_(RowFunctionManager& mgr,
                                                               int64_t cell) {
  auto const cell_string = Geospatial::H3_CellToString(cell);
  return mgr.getOrAddTransient(TRANSIENT_DICT_DB_ID, TRANSIENT_DICT_ID, cell_string);
}

//
// H3_StringToCell(TEXT hex) -> BIGINT
//

EXTENSION_NOINLINE int64_t H3_StringToCell__1__cpu_(RowFunctionManager& mgr,
                                                    TextEncodingNone none_str) {
  return Geospatial::H3_StringToCell(none_str.getString());
}

EXTENSION_NOINLINE int64_t H3_StringToCell__2__cpu_(RowFunctionManager& mgr,
                                                    TextEncodingDict dict_str) {
  std::string str = mgr.getString(GET_DICT_DB_ID(mgr, 0), GET_DICT_ID(mgr, 0), dict_str);
  return Geospatial::H3_StringToCell(str);
}

//
// H3_CellToParent(BIGINT cell) -> BIGINT
//

EXTENSION_NOINLINE int64_t H3_CellToParent__cpu_(RowFunctionManager& mgr,
                                                 int64_t cell,
                                                 int32_t resolution) {
  return Geospatial::H3_CellToParent(cell, resolution);
}

//
// H3_IsValidCell(BIGINT cell) -> BOOL
//

EXTENSION_NOINLINE bool H3_IsValidCell__cpu_(RowFunctionManager& mgr, int64_t cell) {
  return Geospatial::H3_IsValidCell(cell);
}

//
// H3_CellToBoundary_WKT(BIGINT cell) -> TEXT
//

EXTENSION_NOINLINE TextEncodingDict H3_CellToBoundary_WKT__cpu_(RowFunctionManager& mgr,
                                                                int64_t cell) {
  auto const wkt_string = Geospatial::H3_CellToBoundary_WKT(cell);
  return mgr.getOrAddTransient(TRANSIENT_DICT_DB_ID, TRANSIENT_DICT_ID, wkt_string);
}

//
// H3_CellToBoundary(BIGINT cell) -> POLYGON
// H3_CellToPoint(BIGINT cell) -> POINT
//
// These are implemented in H3Runtime.cpp
//

//
// H3_IsPentagon(BIGINT cell) -> BOOL
//

EXTENSION_NOINLINE bool H3_IsPentagon__cpu_(RowFunctionManager& mgr, int64_t cell) {
  return Geospatial::H3_IsPentagon(cell);
}

//
// H3_IsResClassIII(BIGINT cell) -> BOOL
//

EXTENSION_NOINLINE bool H3_IsResClassIII__cpu_(RowFunctionManager& mgr, int64_t cell) {
  return Geospatial::H3_IsResClassIII(cell);
}

//
// H3_GetResolution(BIGINT cell) -> INT
//

EXTENSION_NOINLINE int32_t H3_GetResolution__cpu_(RowFunctionManager& mgr, int64_t cell) {
  return Geospatial::H3_GetResolution(cell);
}

//
// H3_GetBaseCell(BIGINT cell) -> INT
//

EXTENSION_NOINLINE int32_t H3_GetBaseCell__cpu_(RowFunctionManager& mgr, int64_t cell) {
  return Geospatial::H3_GetBaseCell(cell);
}

//
// H3_Distance(BIGINT cellA, BIGINT cellB) -> INT
// Returns -1 when the distance cannot be computed (invalid cells or
// pentagonal distortion between the cells).
//

EXTENSION_NOINLINE int32_t H3_Distance__cpu_(RowFunctionManager& mgr,
                                             int64_t cell_a,
                                             int64_t cell_b) {
  return Geospatial::H3_Distance(cell_a, cell_b);
}

//
// H3_IndexesAreNeighbors(BIGINT cellA, BIGINT cellB) -> BOOL
//

EXTENSION_NOINLINE bool H3_IndexesAreNeighbors__cpu_(RowFunctionManager& mgr,
                                                     int64_t cell_a,
                                                     int64_t cell_b) {
  return Geospatial::H3_IndexesAreNeighbors(cell_a, cell_b);
}

//
// H3_CellAreaM2/H3_CellAreaKm2(BIGINT cell) -> DOUBLE
// Exact area of the cell.
//

EXTENSION_NOINLINE double H3_CellAreaM2__cpu_(RowFunctionManager& mgr, int64_t cell) {
  return Geospatial::H3_CellAreaM2(cell);
}

EXTENSION_NOINLINE double H3_CellAreaKm2__cpu_(RowFunctionManager& mgr, int64_t cell) {
  return Geospatial::H3_CellAreaKm2(cell);
}

//
// H3_EdgeLengthM/H3_EdgeLengthKm(BIGINT cell) -> DOUBLE
// Average edge length for the cell's resolution.
//

EXTENSION_NOINLINE double H3_EdgeLengthM__cpu_(RowFunctionManager& mgr, int64_t cell) {
  return Geospatial::H3_EdgeLengthM(cell);
}

EXTENSION_NOINLINE double H3_EdgeLengthKm__cpu_(RowFunctionManager& mgr, int64_t cell) {
  return Geospatial::H3_EdgeLengthKm(cell);
}

//
// H3_PointDistM/H3_PointDistKm(DOUBLE lat1, DOUBLE lon1, DOUBLE lat2, DOUBLE lon2)
//   -> DOUBLE
// Inputs are in degrees.
//

EXTENSION_NOINLINE double H3_PointDistM__cpu_(RowFunctionManager& mgr,
                                              double lat1,
                                              double lon1,
                                              double lat2,
                                              double lon2) {
  return Geospatial::H3_PointDistM(lat1, lon1, lat2, lon2);
}

EXTENSION_NOINLINE double H3_PointDistKm__cpu_(RowFunctionManager& mgr,
                                               double lat1,
                                               double lon1,
                                               double lat2,
                                               double lon2) {
  return Geospatial::H3_PointDistKm(lat1, lon1, lat2, lon2);
}

//
// H3_HexAreaM2/H3_HexAreaKm2(INT res) -> DOUBLE
// Average hexagon area at the given resolution (excludes pentagons).
//

EXTENSION_NOINLINE double H3_HexAreaM2__cpu_(RowFunctionManager& mgr, int32_t resolution) {
  return Geospatial::H3_HexAreaM2(resolution);
}

EXTENSION_NOINLINE double H3_HexAreaKm2__cpu_(RowFunctionManager& mgr, int32_t resolution) {
  return Geospatial::H3_HexAreaKm2(resolution);
}

#endif  // __CUDACC__
