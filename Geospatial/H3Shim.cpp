/*
 * SPDX-FileCopyrightText: Copyright (c) 2025-2026, NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "Geospatial/H3Shim.h"
#include "Shared/misc.h"

#include <cfloat>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>

#include <h3/h3api.h>

namespace Geospatial {

#define MAX_INDEX_STR_LEN 20

#define MIN_RESOLUTION 0
#define MAX_RESOLUTION 15

#define NULL_DOUBLE DBL_MIN

int64_t H3_LonLatToCell(const double lon, const double lat, const int32_t resolution) {
  if (resolution < MIN_RESOLUTION || resolution > MAX_RESOLUTION) {
    throw std::runtime_error("H3_LonLatToCell: invalid resolution (" +
                             std::to_string(resolution) + ")");
  }
  if (lon == NULL_DOUBLE || lat == NULL_DOUBLE) {
    return H3_NULL;
  }
  LatLng ll{degsToRads(lat), degsToRads(lon)};
  H3Index cell{};
  latLngToCell(&ll, resolution, &cell);
  return shared::reinterpret_bits<int64_t>(cell);
}

std::pair<double, double> H3_CellToLonLat(const int64_t cell_in) {
  auto const cell = shared::reinterpret_bits<H3Index>(cell_in);
  if (cell == H3_NULL) {
    return {NULL_DOUBLE, NULL_DOUBLE};
  }
  LatLng ll;
  cellToLatLng(cell, &ll);
  return {radsToDegs(ll.lng), radsToDegs(ll.lat)};
}

std::string H3_CellToString(const int64_t cell_in) {
  auto const cell = shared::reinterpret_bits<H3Index>(cell_in);
  if (cell == H3_NULL) {
    return "NULL";
  }
  char str[MAX_INDEX_STR_LEN];
  if (h3ToString(cell, str, MAX_INDEX_STR_LEN) != E_SUCCESS) {
    return "NULL";
  }
  return std::string(str);
}

int64_t H3_StringToCell(const std::string& str) {
  H3Index cell{};
  stringToH3(str.c_str(), &cell);
  return shared::reinterpret_bits<int64_t>(cell);
}

int64_t H3_CellToParent(const int64_t cell_in, const int32_t resolution) {
  if (resolution < MIN_RESOLUTION || resolution > MAX_RESOLUTION) {
    throw std::runtime_error("H3_CellToParent: invalid resolution (" +
                             std::to_string(resolution) + ")");
  }
  auto const cell = shared::reinterpret_bits<H3Index>(cell_in);
  if (cell == H3_NULL) {
    return shared::reinterpret_bits<int64_t>(H3_NULL);
  }
  H3Index parent_cell{};
  cellToParent(cell, resolution, &parent_cell);
  return shared::reinterpret_bits<int64_t>(parent_cell);
}

bool H3_IsValidCell(const int64_t cell_in) {
  auto const cell = shared::reinterpret_bits<H3Index>(cell_in);
  if (cell == H3_NULL) {
    return false;
  }
  return (isValidCell(cell) != 0);
}

std::vector<double> H3_CellToBoundary_POLYGON(const int64_t cell_in) {
  auto const cell = shared::reinterpret_bits<H3Index>(cell_in);
  if (cell == H3_NULL) {
    return {};
  }
  CellBoundary cb;
  if (cellToBoundary(cell, &cb) != E_SUCCESS) {
    return {};
  }
  std::vector<double> coords(cb.numVerts * 2);
  int coord_index{};
  for (int i = 0; i < cb.numVerts; i++) {
    coords[coord_index++] = radsToDegs(cb.verts[i].lng);
    coords[coord_index++] = radsToDegs(cb.verts[i].lat);
  }
  return coords;
}

bool H3_IsPentagon(const int64_t cell_in) {
  auto const cell = shared::reinterpret_bits<H3Index>(cell_in);
  if (cell == H3_NULL) {
    return false;
  }
  return (isPentagon(cell) == 1);
}

bool H3_IsResClassIII(const int64_t cell_in) {
  auto const cell = shared::reinterpret_bits<H3Index>(cell_in);
  if (cell == H3_NULL) {
    return false;
  }
  return (isResClassIII(cell) == 1);
}

int32_t H3_GetResolution(const int64_t cell_in) {
  auto const cell = shared::reinterpret_bits<H3Index>(cell_in);
  if (cell == H3_NULL) {
    return -1;
  }
  return getResolution(cell);
}

int32_t H3_GetBaseCell(const int64_t cell_in) {
  auto const cell = shared::reinterpret_bits<H3Index>(cell_in);
  if (cell == H3_NULL) {
    return -1;
  }
  return getBaseCellNumber(cell);
}

// Returns -1 when the grid distance cannot be computed (e.g. either input is
// not a valid cell, or the cells are separated by pentagonal distortion).
int32_t H3_Distance(const int64_t cell_a_in, const int64_t cell_b_in) {
  auto const cell_a = shared::reinterpret_bits<H3Index>(cell_a_in);
  auto const cell_b = shared::reinterpret_bits<H3Index>(cell_b_in);
  if (cell_a == H3_NULL || cell_b == H3_NULL) {
    return -1;
  }
  int64_t distance{};
  if (gridDistance(cell_a, cell_b, &distance) != E_SUCCESS) {
    return -1;
  }
  return static_cast<int32_t>(distance);
}

bool H3_IndexesAreNeighbors(const int64_t cell_a_in, const int64_t cell_b_in) {
  auto const cell_a = shared::reinterpret_bits<H3Index>(cell_a_in);
  auto const cell_b = shared::reinterpret_bits<H3Index>(cell_b_in);
  if (cell_a == H3_NULL || cell_b == H3_NULL) {
    return false;
  }
  int are_neighbors{};
  if (areNeighborCells(cell_a, cell_b, &are_neighbors) != E_SUCCESS) {
    return false;
  }
  return (are_neighbors != 0);
}

double H3_CellAreaM2(const int64_t cell_in) {
  auto const cell = shared::reinterpret_bits<H3Index>(cell_in);
  if (cell == H3_NULL) {
    return NULL_DOUBLE;
  }
  double area{};
  if (cellAreaM2(cell, &area) != E_SUCCESS) {
    return NULL_DOUBLE;
  }
  return area;
}

double H3_CellAreaKm2(const int64_t cell_in) {
  auto const cell = shared::reinterpret_bits<H3Index>(cell_in);
  if (cell == H3_NULL) {
    return NULL_DOUBLE;
  }
  double area{};
  if (cellAreaKm2(cell, &area) != E_SUCCESS) {
    return NULL_DOUBLE;
  }
  return area;
}

// h3lib v4 edgeLengthM/edgeLengthKm operate on directed edge indexes, not
// cells, so the cell variants here return the average edge length for the
// cell's resolution (the v3 edgeLengthM/edgeLengthKm semantics).
double H3_EdgeLengthM(const int64_t cell_in) {
  auto const cell = shared::reinterpret_bits<H3Index>(cell_in);
  if (cell == H3_NULL) {
    return NULL_DOUBLE;
  }
  double length{};
  if (getHexagonEdgeLengthAvgM(getResolution(cell), &length) != E_SUCCESS) {
    return NULL_DOUBLE;
  }
  return length;
}

double H3_EdgeLengthKm(const int64_t cell_in) {
  auto const cell = shared::reinterpret_bits<H3Index>(cell_in);
  if (cell == H3_NULL) {
    return NULL_DOUBLE;
  }
  double length{};
  if (getHexagonEdgeLengthAvgKm(getResolution(cell), &length) != E_SUCCESS) {
    return NULL_DOUBLE;
  }
  return length;
}

// Inputs are in degrees; h3lib expects radians.
double H3_PointDistM(const double lat1,
                     const double lon1,
                     const double lat2,
                     const double lon2) {
  if (lat1 == NULL_DOUBLE || lon1 == NULL_DOUBLE || lat2 == NULL_DOUBLE ||
      lon2 == NULL_DOUBLE) {
    return NULL_DOUBLE;
  }
  LatLng a{degsToRads(lat1), degsToRads(lon1)};
  LatLng b{degsToRads(lat2), degsToRads(lon2)};
  return greatCircleDistanceM(&a, &b);
}

double H3_PointDistKm(const double lat1,
                      const double lon1,
                      const double lat2,
                      const double lon2) {
  if (lat1 == NULL_DOUBLE || lon1 == NULL_DOUBLE || lat2 == NULL_DOUBLE ||
      lon2 == NULL_DOUBLE) {
    return NULL_DOUBLE;
  }
  LatLng a{degsToRads(lat1), degsToRads(lon1)};
  LatLng b{degsToRads(lat2), degsToRads(lon2)};
  return greatCircleDistanceKm(&a, &b);
}

// Average hexagon area at the given resolution (excludes pentagons).
double H3_HexAreaM2(const int32_t resolution) {
  if (resolution < MIN_RESOLUTION || resolution > MAX_RESOLUTION) {
    throw std::runtime_error("H3_HexAreaM2: invalid resolution (" +
                             std::to_string(resolution) + ")");
  }
  double area{};
  if (getHexagonAreaAvgM2(resolution, &area) != E_SUCCESS) {
    return NULL_DOUBLE;
  }
  return area;
}

double H3_HexAreaKm2(const int32_t resolution) {
  if (resolution < MIN_RESOLUTION || resolution > MAX_RESOLUTION) {
    throw std::runtime_error("H3_HexAreaKm2: invalid resolution (" +
                             std::to_string(resolution) + ")");
  }
  double area{};
  if (getHexagonAreaAvgKm2(resolution, &area) != E_SUCCESS) {
    return NULL_DOUBLE;
  }
  return area;
}

std::string H3_CellToBoundary_WKT(const int64_t cell_in) {
  auto const cell = shared::reinterpret_bits<H3Index>(cell_in);
  if (cell == H3_NULL) {
    return "POLYGON EMPTY";
  }
  CellBoundary cb;
  if (cellToBoundary(cell, &cb) != E_SUCCESS) {
    return "POLYGON EMPTY";
  }
  std::ostringstream ss;
  ss << std::setprecision(std::numeric_limits<double>::digits10 + 1) << std::fixed;
  ss << "POLYGON((";
  // repeat first point at end, per OGC and our standard behavior
  for (int i = 0; i <= cb.numVerts; i++) {
    auto const& point = cb.verts[i % cb.numVerts];
    if (i > 0) {
      ss << ", ";
    }
    ss << radsToDegs(point.lng) << " " << radsToDegs(point.lat);
  }
  ss << "))";
  return ss.str();
}

}  // namespace Geospatial
