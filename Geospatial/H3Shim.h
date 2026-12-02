/*
 * SPDX-FileCopyrightText: Copyright (c) 2025-2026, NVIDIA CORPORATION & AFFILIATES. All rights reserved.
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Geospatial {

int64_t H3_LonLatToCell(const double lon, const double lat, const int32_t resolution);

std::pair<double, double> H3_CellToLonLat(const int64_t cell);

std::string H3_CellToString(const int64_t cell);

int64_t H3_StringToCell(const std::string& str);

int64_t H3_CellToParent(const int64_t cell, const int32_t resolution);

bool H3_IsValidCell(const int64_t cell);

std::vector<double> H3_CellToBoundary_POLYGON(const int64_t cell);

std::string H3_CellToBoundary_WKT(const int64_t cell);

bool H3_IsPentagon(const int64_t cell);

bool H3_IsResClassIII(const int64_t cell);

int32_t H3_GetResolution(const int64_t cell);

int32_t H3_GetBaseCell(const int64_t cell);

int32_t H3_Distance(const int64_t cell_a, const int64_t cell_b);

bool H3_IndexesAreNeighbors(const int64_t cell_a, const int64_t cell_b);

double H3_CellAreaM2(const int64_t cell);

double H3_CellAreaKm2(const int64_t cell);

double H3_EdgeLengthM(const int64_t cell);

double H3_EdgeLengthKm(const int64_t cell);

double H3_PointDistM(const double lat1,
                     const double lon1,
                     const double lat2,
                     const double lon2);

double H3_PointDistKm(const double lat1,
                      const double lon1,
                      const double lat2,
                      const double lon2);

double H3_HexAreaM2(const int32_t resolution);

double H3_HexAreaKm2(const int32_t resolution);

}  // namespace Geospatial
