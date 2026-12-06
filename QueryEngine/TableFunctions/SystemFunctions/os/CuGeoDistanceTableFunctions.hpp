/*
 * Copyright 2026 HEAVY.AI, Inc.
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#pragma once

#ifndef __CUDACC__

#include "CuGeoArrowColumn.h"
#include "QueryEngine/heavydbTypes.h"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <type_traits>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace cugeo_tf_detail {

struct WkbColumn {
  std::vector<uint8_t> payload;
  std::vector<int32_t> offsets;
  std::vector<uint8_t> validity;
  // Rows whose stored geometry is EMPTY (zero coords or the degenerate
  // MULTIPOLYGON sentinel fromWkb writes for empty results). Empty inputs
  // produce NULL outputs, matching the reference's distance-family semantics.
  std::vector<uint8_t> empties;

  bool is_empty(const int64_t row) const {
    return (empties[static_cast<size_t>(row) / 8] >> (row % 8)) & 1;
  }
};

int32_t measure_distance_pairs(const WkbColumn& left,
                               const WkbColumn& right,
                               bool dwithin,
                               double radius_m,
                               std::vector<double>& distances,
                               std::vector<uint8_t>& booleans,
                               std::vector<uint8_t>& valid,
                               std::string& error);

// Matches cugeo_geometry_cuda_operation in the cuGeo SDK api.h; kept as plain
// constants so this header stays free of SDK includes for the bitcode build.
constexpr uint32_t kCugeoOpIntersects = 1;
constexpr uint32_t kCugeoOpContains = 2;
constexpr uint32_t kCugeoOpWithin = 3;
constexpr uint32_t kCugeoOpCovers = 4;
constexpr uint32_t kCugeoOpCoveredBy = 5;
constexpr uint32_t kCugeoOpTouches = 7;

// cugeo_geometry_cuda_geometry_overlay operation codes (geometry_operations.h).
constexpr uint32_t kCugeoOverlayIntersection = 1;
constexpr uint32_t kCugeoOverlayDifference = 2;
constexpr uint32_t kCugeoOverlayUnion = 3;
constexpr uint32_t kCugeoOverlaySymDifference = 4;

int32_t evaluate_region_pairs(const WkbColumn& left,
                              const WkbColumn& right,
                              uint32_t operation,
                              std::vector<uint8_t>& booleans,
                              std::vector<uint8_t>& valid,
                              std::string& error);

// DE-9IM cell admit-bits for cugeo_geometry_cuda_relate_request.requirements:
// bits F=1, 0=2, 1=4, 2=8, so T (any dimension) = 14 and '*' = 15.
// The relate domain is Point/Point and Point/polygonal pairs only
// (see CUGEO_RELATE_MEGAPLAN.md). PostGIS equals mask T*F**FFF*.
constexpr std::array<uint8_t, 9> kCugeoRelateEquals{
    14, 15, 1, 15, 15, 1, 1, 1, 15};
// Crosses masks are operand-order-dependent (PostGIS: T*T****** when the
// left operand is the lower dimension, T**T***** when it is the higher).
// LineString/polygonal pairs join the domain upstream
// (agent/5-widen-relate-line-polygonal): line x area is the canonical
// crosses quadrant — the line is the lower dimension, so left-line takes
// LowHigh and left-area takes HighLow. Line/line takes the dim-0 mask
// below (a proper point crossing); same-dim areal pairs and any
// point-right pair take the never mask.
constexpr std::array<uint8_t, 9> kCugeoRelateCrossesLowHigh{
    14, 15, 14, 15, 15, 15, 15, 15, 15};
constexpr std::array<uint8_t, 9> kCugeoRelateCrossesHighLow{
    14, 15, 15, 14, 15, 15, 15, 15, 15};
// Line/line crossing: PostGIS admits only a zero-dimensional
// interior/interior meet (mask 0********).
constexpr std::array<uint8_t, 9> kCugeoRelateCrossesDim0{
    2, 15, 15, 15, 15, 15, 15, 15, 15};
constexpr std::array<uint8_t, 9> kCugeoRelateNever{
    1, 1, 1, 1, 1, 1, 1, 1, 1};
template <typename TL, typename TR>
constexpr const std::array<uint8_t, 9>& relate_crosses_mask() {
  if constexpr (std::is_same_v<TL, GeoLineString> &&
                std::is_same_v<TR, GeoLineString>) {
    return kCugeoRelateCrossesDim0;
  }
  if constexpr (std::is_same_v<TL, GeoPoint>) {
    return kCugeoRelateCrossesLowHigh;
  }
  if constexpr (std::is_same_v<TL, GeoLineString>) {
    if constexpr (std::is_same_v<TR, GeoPoint>) {
      return kCugeoRelateCrossesHighLow;
    }
    return kCugeoRelateCrossesLowHigh;
  }
  if constexpr (std::is_same_v<TR, GeoLineString>) {
    return kCugeoRelateCrossesHighLow;
  }
  return kCugeoRelateNever;
}
// Overlaps T*T***T** — symmetric under operand swap. PostGIS overlaps
// requires equal dimensions, so a mixed-dimension pair takes the never
// mask: without it a crossing line x area matrix (1F20F1102) matches the
// raw pattern and wrongly reports TRUE.
constexpr std::array<uint8_t, 9> kCugeoRelateOverlaps{
    14, 15, 14, 15, 15, 15, 14, 15, 15};
// Same mask with a one-dimensional interior meet for line/line
// (PostGIS 1*T***T**): collinear-overlap lines overlap.
constexpr std::array<uint8_t, 9> kCugeoRelateOverlapsDim1{
    4, 15, 14, 15, 15, 15, 14, 15, 15};
template <typename TL, typename TR>
constexpr const std::array<uint8_t, 9>& relate_overlaps_mask() {
  if constexpr (std::is_same_v<TL, GeoLineString>) {
    if constexpr (std::is_same_v<TR, GeoLineString>) {
      return kCugeoRelateOverlapsDim1;
    }
    return kCugeoRelateNever;
  }
  if constexpr (std::is_same_v<TL, GeoPoint>) {
    if constexpr (std::is_same_v<TR, TL>) {
      return kCugeoRelateOverlaps;
    }
    return kCugeoRelateNever;
  }
  if constexpr (std::is_same_v<TR, GeoPolygon> ||
                std::is_same_v<TR, GeoMultiPolygon>) {
    return kCugeoRelateOverlaps;
  }
  return kCugeoRelateNever;
}

// PostGIS predicate masks on the (left,right) matrix: 'T' admits any non-F
// cell, 'F' admits only F, '*' anything. The region index's upload_families
// admits only Point/LineString/Polygon/MultiPolygon rows, so pairs carrying
// a MultiPoint operand cannot take evaluate_region_pairs; they route
// through relate cells instead — MultiPoint/Point predicates are
// membership, which relate computes exactly.
constexpr std::array<const char*, 4> kCugeoOpMasksIntersects{
    "T********", "*T*******", "***T*****", "****T****"};
constexpr std::array<const char*, 4> kCugeoOpMasksContains{
    "T*****FF*", nullptr, nullptr, nullptr};
constexpr std::array<const char*, 4> kCugeoOpMasksWithin{
    "T*F**F***", nullptr, nullptr, nullptr};
constexpr std::array<const char*, 4> kCugeoOpMasksCovers{
    "T*****FF*", "*T***FF*", "***T*FF*", "****TFF*"};
constexpr std::array<const char*, 4> kCugeoOpMasksCoveredBy{
    "T*F**F***", "**FT*F***", "*TF***F**", "**F*T*F**"};
constexpr std::array<const char*, 4> kCugeoOpMasksTouches{
    "FT*******", "F**T*****", "F***T****", nullptr};

inline const std::array<const char*, 4>& region_pair_op_masks(
    const uint32_t operation) {
  switch (operation) {
    case kCugeoOpIntersects:
      return kCugeoOpMasksIntersects;
    case kCugeoOpContains:
      return kCugeoOpMasksContains;
    case kCugeoOpWithin:
      return kCugeoOpMasksWithin;
    case kCugeoOpCovers:
      return kCugeoOpMasksCovers;
    case kCugeoOpCoveredBy:
      return kCugeoOpMasksCoveredBy;
    default:
      return kCugeoOpMasksTouches;
  }
}

inline bool de9im_cell_matches(const uint8_t cell, const char mask) {
  switch (mask) {
    case 'T':
      return cell != 'F';
    case 'F':
      return cell == 'F';
    case '*':
      return true;
    default:
      return cell == static_cast<uint8_t>(mask);
  }
}

inline bool de9im_matches(const uint8_t* matrix,
                          const std::array<const char*, 4>& masks) {
  for (const char* mask : masks) {
    if (mask == nullptr) {
      break;
    }
    bool hit = true;
    for (int i = 0; i < 9 && hit; ++i) {
      hit = de9im_cell_matches(matrix[i], mask[i]);
    }
    if (hit) {
      return true;
    }
  }
  return false;
}

// Boolean-mode relate: booleans[i] set when the pair's matrix matches the
// per-cell admit-sets; valid[i]==0 marks suppressed pairs (missing/NULL rows).
int32_t evaluate_relate_booleans(const WkbColumn& left,
                                 const WkbColumn& right,
                                 const std::array<uint8_t, 9>& requirements,
                                 std::vector<uint8_t>& booleans,
                                 std::vector<uint8_t>& valid,
                                 std::string& error);

// Matrix-mode relate: cells gets 9 row-major ASCII bytes ('F','0','1','2')
// per pair, validity in valid.
int32_t evaluate_relate_cells(const WkbColumn& left,
                              const WkbColumn& right,
                              std::vector<uint8_t>& cells,
                              std::vector<uint8_t>& valid,
                              std::string& error);

// Per-row MultiPolygon results: polygons[row][poly][ring][interleaved xy].
// valid[row] is 0 for NULL results (NULL operand or SDK-invalid row);
// dropped_parts[row] is 1 when the true result also had lines or points
// (only the polygonal part is emitted).
int32_t evaluate_overlay(
    const WkbColumn& left,
    const WkbColumn& right,
    uint32_t operation,
    std::vector<std::vector<std::vector<std::vector<double>>>>& polygons,
    std::vector<uint8_t>& valid,
    std::vector<uint8_t>& dropped_parts,
    std::string& error);

inline void append_u8(std::vector<uint8_t>& out, const uint8_t value) {
  out.push_back(value);
}

inline void append_u32(std::vector<uint8_t>& out, const uint32_t value) {
  for (uint32_t shift = 0; shift < 32; shift += 8) {
    out.push_back(static_cast<uint8_t>((value >> shift) & 0xff));
  }
}

inline void append_u64(std::vector<uint8_t>& out, const uint64_t value) {
  for (uint32_t shift = 0; shift < 64; shift += 8) {
    out.push_back(static_cast<uint8_t>((value >> shift) & 0xff));
  }
}

inline void append_f64(std::vector<uint8_t>& out, const double value) {
  uint64_t bits;
  static_assert(sizeof(bits) == sizeof(value));
  std::memcpy(&bits, &value, sizeof(bits));
  append_u64(out, bits);
}

inline void append_record_header(std::vector<uint8_t>& out, const uint32_t family) {
  append_u8(out, 1);
  append_u32(out, family);
}

inline void append_xy(std::vector<uint8_t>& out,
                      const std::vector<double>& coords,
                      const size_t point_index) {
  append_f64(out, coords[2 * point_index]);
  append_f64(out, coords[2 * point_index + 1]);
}

inline void append_linestring_body(std::vector<uint8_t>& out,
                                   const std::vector<double>& coords) {
  const uint32_t point_count = static_cast<uint32_t>(coords.size() / 2);
  append_u32(out, point_count);
  for (uint32_t i = 0; i < point_count; ++i) {
    append_xy(out, coords, i);
  }
}

inline bool ring_is_closed(const std::vector<double>& ring) {
  const size_t points = ring.size() / 2;
  return points == 0 ||
         (ring[0] == ring[2 * (points - 1)] && ring[1] == ring[2 * (points - 1) + 1]);
}

inline void append_ring(std::vector<uint8_t>& out, const std::vector<double>& ring) {
  const uint32_t stored_points = static_cast<uint32_t>(ring.size() / 2);
  const bool close = stored_points != 0 && !ring_is_closed(ring);
  append_u32(out, stored_points + (close ? 1 : 0));
  for (uint32_t i = 0; i < stored_points; ++i) {
    append_xy(out, ring, i);
  }
  if (close) {
    append_xy(out, ring, 0);
  }
}

inline void append_polygon_body(std::vector<uint8_t>& out,
                                const std::vector<std::vector<double>>& rings) {
  append_u32(out, static_cast<uint32_t>(rings.size()));
  for (const auto& ring : rings) {
    append_ring(out, ring);
  }
}

inline void append_geometry_wkb(const Geo::Point2D& point, std::vector<uint8_t>& out) {
  append_record_header(out, 1);
  append_f64(out, point.x);
  append_f64(out, point.y);
}

inline void append_geometry_wkb(const Geo::LineString& line, std::vector<uint8_t>& out) {
  const auto coords = line.toCoords();
  append_record_header(out, 2);
  append_linestring_body(out, coords);
}

inline void append_geometry_wkb(const Geo::Polygon& polygon, std::vector<uint8_t>& out) {
  const auto rings = polygon.toCoords();
  append_record_header(out, 3);
  append_polygon_body(out, rings);
}

inline void append_geometry_wkb(const Geo::MultiPoint& multipoint,
                                std::vector<uint8_t>& out) {
  const auto coords = multipoint.toCoords();
  append_record_header(out, 4);
  append_u32(out, static_cast<uint32_t>(coords.size() / 2));
  for (size_t i = 0; i < coords.size() / 2; ++i) {
    append_record_header(out, 1);
    append_xy(out, coords, i);
  }
}

inline void append_geometry_wkb(const Geo::MultiLineString& multiline,
                                std::vector<uint8_t>& out) {
  const auto lines = multiline.toCoords();
  append_record_header(out, 5);
  append_u32(out, static_cast<uint32_t>(lines.size()));
  for (const auto& line : lines) {
    append_record_header(out, 2);
    append_linestring_body(out, line);
  }
}

inline void append_geometry_wkb(const Geo::MultiPolygon& multipolygon,
                                std::vector<uint8_t>& out) {
  const auto polygons = multipolygon.toCoords();
  append_record_header(out, 6);
  append_u32(out, static_cast<uint32_t>(polygons.size()));
  for (const auto& polygon : polygons) {
    append_record_header(out, 3);
    append_polygon_body(out, polygon);
  }
}

// geometry_is_empty, GeoArrowColumn + the flatbuffer→GeoArrow marshal live
// in CuGeoArrowColumn.h — shared with the executor's cursor seam (G2-B).


inline bool bitmap_bit(const std::vector<uint8_t>& bitmap, const int64_t row) {
  return (bitmap[static_cast<size_t>(row) / 8] >> (row % 8)) & 1;
}

int32_t measure_distance_pairs(const GeoArrowColumn& left,
                               const GeoArrowColumn& right,
                               bool dwithin,
                               double radius_m,
                               std::vector<double>& distances,
                               std::vector<uint8_t>& booleans,
                               std::vector<uint8_t>& valid,
                               std::string& error);

int32_t evaluate_region_pairs(const GeoArrowColumn& left,
                              const GeoArrowColumn& right,
                              uint32_t operation,
                              std::vector<uint8_t>& booleans,
                              std::vector<uint8_t>& valid,
                              std::string& error);

int32_t evaluate_relate_booleans(const GeoArrowColumn& left,
                                 const GeoArrowColumn& right,
                                 const std::array<uint8_t, 9>& requirements,
                                 std::vector<uint8_t>& booleans,
                                 std::vector<uint8_t>& valid,
                                 std::string& error);

int32_t evaluate_relate_cells(const GeoArrowColumn& left,
                              const GeoArrowColumn& right,
                              std::vector<uint8_t>& cells,
                              std::vector<uint8_t>& valid,
                              std::string& error);

// Region-pair predicates over a MultiPoint operand: the region index
// declines family-4 rows, so these route through relate cells and match
// the op's PostGIS masks host-side. Pairs relate does not admit (a
// MultiPoint meeting LineString, polygonal or MultiPoint) still refuse
// at the SDK with its capability-gap status.
template <typename ColumnT>
int32_t evaluate_mp_pairs(const ColumnT& left,
                          const ColumnT& right,
                          const uint32_t operation,
                          std::vector<uint8_t>& booleans,
                          std::vector<uint8_t>& valid,
                          std::string& error) {
  std::vector<uint8_t> cells;
  const auto status = evaluate_relate_cells(left, right, cells, valid, error);
  if (status != 0) {
    return status;
  }
  const auto& masks = region_pair_op_masks(operation);
  const auto rows = valid.size();
  booleans.assign(rows, 0);
  for (size_t i = 0; i < rows; ++i) {
    booleans[i] = valid[i] && de9im_matches(cells.data() + 9 * i, masks);
  }
  return 0;
}

int32_t evaluate_overlay(
    const GeoArrowColumn& left,
    const GeoArrowColumn& right,
    uint32_t operation,
    std::vector<std::vector<std::vector<std::vector<double>>>>& polygons,
    std::vector<uint8_t>& valid,
    std::vector<uint8_t>& dropped_parts,
    std::string& error);

template <typename T>
WkbColumn column_to_wkb(const Column<T>& column) {
  if (geoarrow_is_packed(column.flatbuffer_)) {
    throw std::runtime_error(
        "cuGeo WKB input path cannot read a packed GeoArrow column "
        "(CUGEO_PACKED_OUTPUT produces GeoArrow-only intermediates)");
  }
  WkbColumn result;
  const int64_t rows = column.size();
  result.offsets.reserve(static_cast<size_t>(rows) + 1);
  const size_t bitmap_bytes = static_cast<size_t>((rows + 7) / 8);
  result.validity.assign(bitmap_bytes, 0);
  result.empties.assign(bitmap_bytes, 0);
  result.offsets.push_back(0);
  for (int64_t row = 0; row < rows; ++row) {
    if (!column.isNull(row)) {
      const auto geom = column[row];
      if (geometry_is_empty(geom)) {
        result.empties[static_cast<size_t>(row) / 8] |=
            static_cast<uint8_t>(1u << (row % 8));
      } else {
        result.validity[static_cast<size_t>(row) / 8] |=
            static_cast<uint8_t>(1u << (row % 8));
        append_geometry_wkb(geom, result.payload);
        if (result.payload.size() > std::numeric_limits<int32_t>::max()) {
          throw std::runtime_error("cuGeo WKB payload exceeds int32 offsets");
        }
      }
    }
    result.offsets.push_back(static_cast<int32_t>(result.payload.size()));
  }
  return result;
}

}  // namespace cugeo_tf_detail

// clang-format off
/*
  UDTF: tf_cugeo_geog_distance__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<double> distance_m,
  TL=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiLineString, GeoMultiPolygon],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiLineString, GeoMultiPolygon]

  UDTF: tf_cugeo_geog_dwithin__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms,
  double radius_m) ->
  Column<int64_t> row_id, Column<bool> is_within,
  TL=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiLineString, GeoMultiPolygon],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiLineString, GeoMultiPolygon]

  UDTF: tf_cugeo_st_intersects__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> intersects,
  TL=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon]

  UDTF: tf_cugeo_st_contains__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon]

  UDTF: tf_cugeo_st_within__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon]

  UDTF: tf_cugeo_st_covers__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon]

  UDTF: tf_cugeo_st_coveredby__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon]

  UDTF: tf_cugeo_st_touches__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon]

  UDTF: tf_cugeo_st_disjoint__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon]

  UDTF: tf_cugeo_st_equals__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon]

  UDTF: tf_cugeo_st_equals__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon],
  TR=[GeoPoint]

  UDTF: tf_cugeo_st_equals__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPolygon, GeoMultiPolygon],
  TR=[GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_equals__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoLineString],
  TR=[GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_equals__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPolygon, GeoMultiPolygon],
  TR=[GeoLineString]

  UDTF: tf_cugeo_st_equals__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoLineString],
  TR=[GeoLineString]

  UDTF: tf_cugeo_st_crosses__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon]

  UDTF: tf_cugeo_st_crosses__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon],
  TR=[GeoPoint]

  UDTF: tf_cugeo_st_crosses__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPolygon, GeoMultiPolygon],
  TR=[GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_crosses__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoLineString],
  TR=[GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_crosses__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPolygon, GeoMultiPolygon],
  TR=[GeoLineString]

  UDTF: tf_cugeo_st_crosses__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoLineString],
  TR=[GeoLineString]

  UDTF: tf_cugeo_st_overlaps__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon]

  UDTF: tf_cugeo_st_overlaps__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon],
  TR=[GeoPoint]

  UDTF: tf_cugeo_st_overlaps__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPolygon, GeoMultiPolygon],
  TR=[GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_overlaps__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoLineString],
  TR=[GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_overlaps__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPolygon, GeoMultiPolygon],
  TR=[GeoLineString]

  UDTF: tf_cugeo_st_overlaps__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoLineString],
  TR=[GeoLineString]

  UDTF: tf_cugeo_st_relate__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<TextEncodingNone> relate,
  TL=[GeoPoint],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon]

  UDTF: tf_cugeo_st_relate__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<TextEncodingNone> relate,
  TL=[GeoLineString, GeoPolygon, GeoMultiPoint, GeoMultiPolygon],
  TR=[GeoPoint]

  UDTF: tf_cugeo_st_relate__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<TextEncodingNone> relate,
  TL=[GeoPolygon, GeoMultiPolygon],
  TR=[GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_relate__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<TextEncodingNone> relate,
  TL=[GeoLineString],
  TR=[GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_relate__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<TextEncodingNone> relate,
  TL=[GeoPolygon, GeoMultiPolygon],
  TR=[GeoLineString]

  UDTF: tf_cugeo_st_relate__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<TextEncodingNone> relate,
  TL=[GeoLineString],
  TR=[GeoLineString]

  UDTF: tf_cugeo_st_intersection__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<GeoMultiPolygon> geom, Column<bool> dropped_parts,
  TL=[GeoPolygon, GeoMultiPolygon],
  TR=[GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_difference__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<GeoMultiPolygon> geom, Column<bool> dropped_parts,
  TL=[GeoPolygon, GeoMultiPolygon],
  TR=[GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_union__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<GeoMultiPolygon> geom, Column<bool> dropped_parts,
  TL=[GeoPolygon, GeoMultiPolygon],
  TR=[GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_symdifference__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<GeoMultiPolygon> geom, Column<bool> dropped_parts,
  TL=[GeoPolygon, GeoMultiPolygon],
  TR=[GeoPolygon, GeoMultiPolygon]
*/
// clang-format on

template <typename TL, typename TR>
TEMPLATE_NOINLINE int32_t tf_cugeo_geog_distance__cpu_template(
    TableFunctionManager& mgr,
    const Column<TL>& left_geo,
    const Column<TR>& right_geo,
    Column<int64_t>& row_id,
    Column<double>& distance_m) {
  if (left_geo.size() != right_geo.size()) {
    return mgr.ERROR_MESSAGE("cuGeo distance inputs have different row counts");
  }
  try {
    std::vector<double> distances;
    std::vector<uint8_t> booleans;
    std::vector<uint8_t> valid;
    std::vector<uint8_t> left_empties;
    std::vector<uint8_t> right_empties;
    std::string error;
    int32_t status;
    if (cugeo_tf_detail::input_format_is_wkb()) {
      const auto left = cugeo_tf_detail::column_to_wkb(left_geo);
      const auto right = cugeo_tf_detail::column_to_wkb(right_geo);
      left_empties = left.empties;
      right_empties = right.empties;
      status = cugeo_tf_detail::measure_distance_pairs(
          left, right, false, 0.0, distances, booleans, valid, error);
    } else {
      const auto left = cugeo_tf_detail::column_to_geoarrow(left_geo);
      const auto right = cugeo_tf_detail::column_to_geoarrow(right_geo);
      left_empties = left.empties;
      right_empties = right.empties;
      status = cugeo_tf_detail::measure_distance_pairs(
          left, right, false, 0.0, distances, booleans, valid, error);
    }
    if (status != 0) {
      return mgr.ERROR_MESSAGE(error);
    }
    const auto rows = left_geo.size();
    mgr.set_output_row_size(rows);
    for (int64_t i = 0; i < rows; ++i) {
      row_id[i] = i;
      if (valid[static_cast<size_t>(i)] &&
          !cugeo_tf_detail::bitmap_bit(left_empties, i) &&
          !cugeo_tf_detail::bitmap_bit(right_empties, i)) {
        distance_m[i] = distances[static_cast<size_t>(i)];
      } else {
        distance_m.setNull(i);
      }
    }
    return rows;
  } catch (const std::exception& e) {
    return mgr.ERROR_MESSAGE(std::string("cuGeo distance bridge: ") + e.what());
  } catch (...) {
    return mgr.ERROR_MESSAGE("cuGeo distance bridge: unknown exception");
  }
}

template <typename TL, typename TR>
TEMPLATE_NOINLINE int32_t tf_cugeo_geog_dwithin__cpu_template(
    TableFunctionManager& mgr,
    const Column<TL>& left_geo,
    const Column<TR>& right_geo,
    const double radius_m,
    Column<int64_t>& row_id,
    Column<bool>& is_within) {
  if (left_geo.size() != right_geo.size()) {
    return mgr.ERROR_MESSAGE("cuGeo dwithin inputs have different row counts");
  }
  try {
    std::vector<double> distances;
    std::vector<uint8_t> booleans;
    std::vector<uint8_t> valid;
    std::vector<uint8_t> left_empties;
    std::vector<uint8_t> right_empties;
    std::string error;
    int32_t status;
    if (cugeo_tf_detail::input_format_is_wkb()) {
      const auto left = cugeo_tf_detail::column_to_wkb(left_geo);
      const auto right = cugeo_tf_detail::column_to_wkb(right_geo);
      left_empties = left.empties;
      right_empties = right.empties;
      status = cugeo_tf_detail::measure_distance_pairs(
          left, right, true, radius_m, distances, booleans, valid, error);
    } else {
      const auto left = cugeo_tf_detail::column_to_geoarrow(left_geo);
      const auto right = cugeo_tf_detail::column_to_geoarrow(right_geo);
      left_empties = left.empties;
      right_empties = right.empties;
      status = cugeo_tf_detail::measure_distance_pairs(
          left, right, true, radius_m, distances, booleans, valid, error);
    }
    if (status != 0) {
      return mgr.ERROR_MESSAGE(error);
    }
    const auto rows = left_geo.size();
    mgr.set_output_row_size(rows);
    auto* within_bytes = reinterpret_cast<int8_t*>(is_within.getPtr());
    for (int64_t i = 0; i < rows; ++i) {
      row_id[i] = i;
      // Column<bool>::setNull would store serialized_null_value<bool>() (=1),
      // colliding with true; SQL kBOOLEAN nulls use the int8 sentinel -128.
      if (valid[static_cast<size_t>(i)] && !cugeo_tf_detail::cursor_geo_is_null(left_geo, i) &&
          !cugeo_tf_detail::cursor_geo_is_null(right_geo, i) &&
          !cugeo_tf_detail::bitmap_bit(left_empties, i) &&
          !cugeo_tf_detail::bitmap_bit(right_empties, i)) {
        within_bytes[i] = booleans[static_cast<size_t>(i)] != 0 ? 1 : 0;
      } else {
        within_bytes[i] = static_cast<int8_t>(inline_int_null_value<int8_t>());
      }
    }
    return rows;
  } catch (const std::exception& e) {
    return mgr.ERROR_MESSAGE(std::string("cuGeo dwithin bridge: ") + e.what());
  } catch (...) {
    return mgr.ERROR_MESSAGE("cuGeo dwithin bridge: unknown exception");
  }
}

// Shared body for the topology-predicate TFs backed by evaluate_region_pairs.
// negate emits the boolean complement for valid rows (DISJOINT = NOT INTERSECTS);
// NULL/empty rows still produce the int8 -128 sentinel, never a literal bool.
template <typename TL, typename TR>
int32_t cugeo_region_pairs_tf(TableFunctionManager& mgr,
                              const Column<TL>& left_geo,
                              const Column<TR>& right_geo,
                              const uint32_t operation,
                              const bool negate,
                              const char* op_name,
                              Column<int64_t>& row_id,
                              Column<bool>& result) {
  if (left_geo.size() != right_geo.size()) {
    return mgr.ERROR_MESSAGE(std::string("cuGeo ") + op_name +
                             " inputs have different row counts");
  }
  try {
    std::vector<uint8_t> booleans;
    std::vector<uint8_t> valid;
    std::vector<uint8_t> left_empties;
    std::vector<uint8_t> right_empties;
    std::string error;
    constexpr bool mp_operand = std::is_same_v<TL, GeoMultiPoint> ||
                                std::is_same_v<TR, GeoMultiPoint>;
    int32_t status;
    if (cugeo_tf_detail::input_format_is_wkb()) {
      const auto left = cugeo_tf_detail::column_to_wkb(left_geo);
      const auto right = cugeo_tf_detail::column_to_wkb(right_geo);
      left_empties = left.empties;
      right_empties = right.empties;
      status =
          mp_operand ? cugeo_tf_detail::evaluate_mp_pairs(
                           left, right, operation, booleans, valid, error)
                     : cugeo_tf_detail::evaluate_region_pairs(
                           left, right, operation, booleans, valid, error);
    } else {
      const auto left = cugeo_tf_detail::column_to_geoarrow(left_geo);
      const auto right = cugeo_tf_detail::column_to_geoarrow(right_geo);
      left_empties = left.empties;
      right_empties = right.empties;
      status =
          mp_operand ? cugeo_tf_detail::evaluate_mp_pairs(
                           left, right, operation, booleans, valid, error)
                     : cugeo_tf_detail::evaluate_region_pairs(
                           left, right, operation, booleans, valid, error);
    }
    if (status != 0) {
      return mgr.ERROR_MESSAGE(error);
    }
    const auto rows = left_geo.size();
    mgr.set_output_row_size(rows);
    auto* out_bytes = reinterpret_cast<int8_t*>(result.getPtr());
    for (int64_t i = 0; i < rows; ++i) {
      row_id[i] = i;
      // Same bool-null sentinel convention as tf_cugeo_geog_dwithin.
      if (valid[static_cast<size_t>(i)] && !cugeo_tf_detail::cursor_geo_is_null(left_geo, i) &&
          !cugeo_tf_detail::cursor_geo_is_null(right_geo, i) &&
          !cugeo_tf_detail::bitmap_bit(left_empties, i) &&
          !cugeo_tf_detail::bitmap_bit(right_empties, i)) {
        const bool answer = booleans[static_cast<size_t>(i)] != 0;
        out_bytes[i] = (negate ? !answer : answer) ? 1 : 0;
      } else {
        out_bytes[i] = static_cast<int8_t>(inline_int_null_value<int8_t>());
      }
    }
    return rows;
  } catch (const std::exception& e) {
    return mgr.ERROR_MESSAGE(std::string("cuGeo ") + op_name +
                             " bridge: " + e.what());
  } catch (...) {
    return mgr.ERROR_MESSAGE(std::string("cuGeo ") + op_name +
                             " bridge: unknown exception");
  }
}

#define CUGEO_REGION_PAIRS_TF(func_name, operation, negate, op_name, out_col)   \
  template <typename TL, typename TR>                                          \
  TEMPLATE_NOINLINE int32_t func_name(TableFunctionManager& mgr,               \
                                      const Column<TL>& left_geo,              \
                                      const Column<TR>& right_geo,             \
                                      Column<int64_t>& row_id,                 \
                                      Column<bool>& out_col) {                 \
    return cugeo_region_pairs_tf(                                              \
        mgr, left_geo, right_geo, operation, negate, op_name, row_id, out_col); \
  }

CUGEO_REGION_PAIRS_TF(tf_cugeo_st_intersects__cpu_template,
                      cugeo_tf_detail::kCugeoOpIntersects, false, "intersects",
                      intersects)
CUGEO_REGION_PAIRS_TF(tf_cugeo_st_contains__cpu_template,
                      cugeo_tf_detail::kCugeoOpContains, false, "contains",
                      result)
CUGEO_REGION_PAIRS_TF(tf_cugeo_st_within__cpu_template,
                      cugeo_tf_detail::kCugeoOpWithin, false, "within",
                      result)
CUGEO_REGION_PAIRS_TF(tf_cugeo_st_covers__cpu_template,
                      cugeo_tf_detail::kCugeoOpCovers, false, "covers",
                      result)
CUGEO_REGION_PAIRS_TF(tf_cugeo_st_coveredby__cpu_template,
                      cugeo_tf_detail::kCugeoOpCoveredBy, false, "coveredby",
                      result)
CUGEO_REGION_PAIRS_TF(tf_cugeo_st_touches__cpu_template,
                      cugeo_tf_detail::kCugeoOpTouches, false, "touches",
                      result)
CUGEO_REGION_PAIRS_TF(tf_cugeo_st_disjoint__cpu_template,
                      cugeo_tf_detail::kCugeoOpIntersects, true, "disjoint",
                      result)

#undef CUGEO_REGION_PAIRS_TF

// st_equals/st_crosses/st_overlaps via boolean-mode relate with one mask
// per TF. Instantiated for the whole admitted relate domain (Point/Point
// and Point/polygonal, either order) — see the mask comments in
// cugeo_tf_detail for why that gives correct PostGIS answers already.
#define CUGEO_RELATE_MASK_TF(name, mask, errmsg, outcol)                     \
  template <typename TL, typename TR>                                       \
  TEMPLATE_NOINLINE int32_t name(TableFunctionManager& mgr,                 \
                                 const Column<TL>& left_geo,                \
                                 const Column<TR>& right_geo,               \
                                 Column<int64_t>& row_id,                   \
                                 Column<bool>& result) {                    \
    if (left_geo.size() != right_geo.size()) {                              \
      return mgr.ERROR_MESSAGE(errmsg " inputs have different row counts"); \
    }                                                                       \
    try {                                                                   \
      std::vector<uint8_t> booleans;                                        \
      std::vector<uint8_t> valid;                                           \
      std::vector<uint8_t> left_empties;                                    \
      std::vector<uint8_t> right_empties;                                   \
      std::string error;                                                    \
      int32_t status;                                                       \
      if (cugeo_tf_detail::input_format_is_wkb()) {                         \
        const auto left = cugeo_tf_detail::column_to_wkb(left_geo);         \
        const auto right = cugeo_tf_detail::column_to_wkb(right_geo);       \
        left_empties = left.empties;                                        \
        right_empties = right.empties;                                      \
        status = cugeo_tf_detail::evaluate_relate_booleans(                 \
            left, right, mask, booleans, valid, error);                     \
      } else {                                                              \
        const auto left = cugeo_tf_detail::column_to_geoarrow(left_geo);    \
        const auto right = cugeo_tf_detail::column_to_geoarrow(right_geo);  \
        left_empties = left.empties;                                        \
        right_empties = right.empties;                                      \
        status = cugeo_tf_detail::evaluate_relate_booleans(                 \
            left, right, mask, booleans, valid, error);                     \
      }                                                                     \
      if (status != 0) {                                                    \
        return mgr.ERROR_MESSAGE(error);                                    \
      }                                                                     \
      const auto rows = left_geo.size();                                    \
      mgr.set_output_row_size(rows);                                        \
      auto* out_bytes = reinterpret_cast<int8_t*>(result.getPtr());         \
      for (int64_t i = 0; i < rows; ++i) {                                  \
        row_id[i] = i;                                                      \
        if (valid[static_cast<size_t>(i)] && !cugeo_tf_detail::cursor_geo_is_null(left_geo, i) &&         \
            !cugeo_tf_detail::cursor_geo_is_null(right_geo, i) &&                                         \
            !cugeo_tf_detail::bitmap_bit(left_empties, i) &&                \
            !cugeo_tf_detail::bitmap_bit(right_empties, i)) {               \
          out_bytes[i] = booleans[static_cast<size_t>(i)] != 0 ? 1 : 0;     \
        } else {                                                            \
          out_bytes[i] = static_cast<int8_t>(inline_int_null_value<int8_t>()); \
        }                                                                   \
      }                                                                     \
      return rows;                                                          \
    } catch (const std::exception& e) {                                     \
      return mgr.ERROR_MESSAGE(std::string(errmsg " bridge: ") + e.what()); \
    } catch (...) {                                                         \
      return mgr.ERROR_MESSAGE(errmsg " bridge: unknown exception");        \
    }                                                                       \
  }

CUGEO_RELATE_MASK_TF(tf_cugeo_st_equals__cpu_template,
                     cugeo_tf_detail::kCugeoRelateEquals, "cuGeo equals",
                     result)
CUGEO_RELATE_MASK_TF(tf_cugeo_st_crosses__cpu_template,
                     (cugeo_tf_detail::relate_crosses_mask<TL, TR>()),
                     "cuGeo crosses", result)
CUGEO_RELATE_MASK_TF(tf_cugeo_st_overlaps__cpu_template,
                     (cugeo_tf_detail::relate_overlaps_mask<TL, TR>()),
                     "cuGeo overlaps", result)

#undef CUGEO_RELATE_MASK_TF

// Shared body for the overlay TFs (G3): SDK overlay → GeoArrow export →
// Column<GeoMultiPolygon>. Every result row is written as a MultiPolygon;
// rows whose true result also has lines or points emit the polygonal part
// and set dropped_parts. EMPTY results (e.g. disjoint intersection) decode
// as zero-part multipolygons; NULL results (NULL operand / invalid row)
// come out NULL.
template <typename TL, typename TR>
int32_t cugeo_overlay_tf(TableFunctionManager& mgr,
                         const Column<TL>& left_geo,
                         const Column<TR>& right_geo,
                         const uint32_t operation,
                         const char* op_name,
                         Column<int64_t>& row_id,
                         Column<GeoMultiPolygon>& geom,
                         Column<bool>& dropped_parts) {
  if (left_geo.size() != right_geo.size()) {
    return mgr.ERROR_MESSAGE(std::string("cuGeo ") + op_name +
                             " inputs have different row counts");
  }
  try {
    std::vector<std::vector<std::vector<std::vector<double>>>> polygons;
    std::vector<uint8_t> valid;
    std::vector<uint8_t> parts;
    std::vector<uint8_t> left_empties;
    std::vector<uint8_t> right_empties;
    std::string error;
    int32_t status;
    if (cugeo_tf_detail::input_format_is_wkb()) {
      const auto left = cugeo_tf_detail::column_to_wkb(left_geo);
      const auto right = cugeo_tf_detail::column_to_wkb(right_geo);
      left_empties = left.empties;
      right_empties = right.empties;
      status = cugeo_tf_detail::evaluate_overlay(
          left, right, operation, polygons, valid, parts, error);
    } else {
      const auto left = cugeo_tf_detail::column_to_geoarrow(left_geo);
      const auto right = cugeo_tf_detail::column_to_geoarrow(right_geo);
      left_empties = left.empties;
      right_empties = right.empties;
      status = cugeo_tf_detail::evaluate_overlay(
          left, right, operation, polygons, valid, parts, error);
    }
    if (status != 0) {
      return mgr.ERROR_MESSAGE(error);
    }
    const auto rows = left_geo.size();
    // Varlen output contract: declare the total leaf point count before
    // sizing rows — geom is output column index 1 (row_id, geom,
    // dropped_parts).
    int64_t total_points = 0;
    int64_t npolys_total = 0;
    int64_t nrings_total = 0;
    for (const auto& row : polygons) {
      npolys_total += static_cast<int64_t>(row.size());
      for (const auto& poly : row) {
        nrings_total += static_cast<int64_t>(poly.size());
        for (const auto& ring : poly) {
          total_points += static_cast<int64_t>(ring.size() / 2);
        }
      }
    }
    if (cugeo_tf_detail::geoarrow_packed_output_enabled()) {
      // G2-C: emit the packed GeoArrow blob straight into the output
      // arena — chained cuGeo consumers adopt it zero-copy and no
      // flatbuffer items are ever written. The arena is flatbuffer-sized
      // by contract, so pad the declared value count to cover the packed
      // header + offsets + bitmaps + counts sections as well as the coords.
      mgr.set_output_item_values_total_number(
          1, total_points + 2 * npolys_total + 2 * nrings_total + rows + 16);
      mgr.set_output_row_size(rows);
      auto* parts_bytes = reinterpret_cast<int8_t*>(dropped_parts.getPtr());
      cugeo_tf_detail::GeoArrowColumn packed_col;
      packed_col.family = cugeo_tf_detail::GeoArrowFamily::MultiPolygon;
      packed_col.depth = 3;
      packed_col.rows = rows;
      packed_col.coords.reserve(2 * (total_points + npolys_total));
      packed_col.level_offsets[0].reserve(nrings_total + 1);
      packed_col.level_offsets[0].push_back(0);
      packed_col.level_offsets[1].reserve(npolys_total + 1);
      packed_col.level_offsets[1].push_back(0);
      packed_col.level_offsets[2].reserve(rows + 1);
      packed_col.level_offsets[2].push_back(0);
      const size_t bitmap_bytes = static_cast<size_t>((rows + 7) / 8);
      packed_col.validity.assign(bitmap_bytes, 0);
      packed_col.empties.assign(bitmap_bytes, 0);
      for (int64_t i = 0; i < rows; ++i) {
        row_id[i] = i;
        parts_bytes[i] = parts[static_cast<size_t>(i)] ? 1 : 0;
        if (valid[static_cast<size_t>(i)] &&
            !cugeo_tf_detail::cursor_geo_is_null(left_geo, i) &&
            !cugeo_tf_detail::cursor_geo_is_null(right_geo, i) &&
            !cugeo_tf_detail::bitmap_bit(left_empties, i) &&
            !cugeo_tf_detail::bitmap_bit(right_empties, i)) {
          if (polygons[static_cast<size_t>(i)].empty()) {
            packed_col.empties[static_cast<size_t>(i) / 8] |=
                static_cast<uint8_t>(1u << (i % 8));
            cugeo_tf_detail::geoarrow_null(packed_col);
          } else {
            packed_col.validity[static_cast<size_t>(i) / 8] |=
                static_cast<uint8_t>(1u << (i % 8));
            cugeo_tf_detail::geoarrow_row(packed_col, polygons[static_cast<size_t>(i)]);
          }
        } else {
          cugeo_tf_detail::geoarrow_null(packed_col);
        }
      }
      const size_t payload = cugeo_tf_detail::geoarrow_packed_size(packed_col);
      const int64_t arena = FlatBufferManager::getBufferSize(geom.flatbuffer_);
      if (arena < static_cast<int64_t>(payload)) {
        return mgr.ERROR_MESSAGE("cuGeo packed output: arena smaller than payload");
      }
      cugeo_tf_detail::geoarrow_pack(packed_col, geom.flatbuffer_, arena);
      return rows;
    }
    mgr.set_output_item_values_total_number(1, total_points);
    mgr.set_output_row_size(rows);
    auto* parts_bytes = reinterpret_cast<int8_t*>(dropped_parts.getPtr());
    for (int64_t i = 0; i < rows; ++i) {
      row_id[i] = i;
      parts_bytes[i] = parts[static_cast<size_t>(i)] ? 1 : 0;
      if (valid[static_cast<size_t>(i)] && !cugeo_tf_detail::cursor_geo_is_null(left_geo, i) &&
          !cugeo_tf_detail::cursor_geo_is_null(right_geo, i) &&
          !cugeo_tf_detail::bitmap_bit(left_empties, i) &&
          !cugeo_tf_detail::bitmap_bit(right_empties, i)) {
        const auto from_status = geom[i].fromCoords(polygons[static_cast<size_t>(i)]);
        if (from_status != FlatBufferManager::Status::Success) {
          geom.setNull(i);
        }
      } else {
        geom.setNull(i);
      }
    }
    return rows;
  } catch (const std::exception& e) {
    return mgr.ERROR_MESSAGE(std::string("cuGeo ") + op_name +
                             " bridge: " + e.what());
  } catch (...) {
    return mgr.ERROR_MESSAGE(std::string("cuGeo ") + op_name +
                             " bridge: unknown exception");
  }
}

#define CUGEO_OVERLAY_TF(func_name, operation, op_name)                          template <typename TL, typename TR>                                          TEMPLATE_NOINLINE int32_t func_name(TableFunctionManager& mgr,                                                   const Column<TL>& left_geo,                                                  const Column<TR>& right_geo,                                                 Column<int64_t>& row_id,                                                     Column<GeoMultiPolygon>& geom,                                               Column<bool>& dropped_parts) {             return cugeo_overlay_tf(                                                         mgr, left_geo, right_geo, operation, op_name, row_id, geom,                  dropped_parts);                                                        }

CUGEO_OVERLAY_TF(tf_cugeo_st_intersection__cpu_template,
                 cugeo_tf_detail::kCugeoOverlayIntersection, "intersection")
CUGEO_OVERLAY_TF(tf_cugeo_st_difference__cpu_template,
                 cugeo_tf_detail::kCugeoOverlayDifference, "difference")
CUGEO_OVERLAY_TF(tf_cugeo_st_union__cpu_template,
                 cugeo_tf_detail::kCugeoOverlayUnion, "union")
CUGEO_OVERLAY_TF(tf_cugeo_st_symdifference__cpu_template,
                 cugeo_tf_detail::kCugeoOverlaySymDifference, "symdifference")

#undef CUGEO_OVERLAY_TF

// st_relate via matrix-mode relate: one 9-char row-major DE-9IM per pair,
// NULL for masked rows. Instantiated only for the SDK relate domain
// (Point/Point, Point/polygonal, polygonal/Point).
template <typename TL, typename TR>
TEMPLATE_NOINLINE int32_t tf_cugeo_st_relate__cpu_template(
    TableFunctionManager& mgr,
    const Column<TL>& left_geo,
    const Column<TR>& right_geo,
    Column<int64_t>& row_id,
    Column<TextEncodingNone>& relate) {
  if (left_geo.size() != right_geo.size()) {
    return mgr.ERROR_MESSAGE("cuGeo relate inputs have different row counts");
  }
  try {
    std::vector<uint8_t> cells;
    std::vector<uint8_t> valid;
    std::vector<uint8_t> left_empties;
    std::vector<uint8_t> right_empties;
    std::string error;
    int32_t status;
    if (cugeo_tf_detail::input_format_is_wkb()) {
      const auto left = cugeo_tf_detail::column_to_wkb(left_geo);
      const auto right = cugeo_tf_detail::column_to_wkb(right_geo);
      left_empties = left.empties;
      right_empties = right.empties;
      status = cugeo_tf_detail::evaluate_relate_cells(
          left, right, cells, valid, error);
    } else {
      const auto left = cugeo_tf_detail::column_to_geoarrow(left_geo);
      const auto right = cugeo_tf_detail::column_to_geoarrow(right_geo);
      left_empties = left.empties;
      right_empties = right.empties;
      status = cugeo_tf_detail::evaluate_relate_cells(
          left, right, cells, valid, error);
    }
    if (status != 0) {
      return mgr.ERROR_MESSAGE(error);
    }
    const auto rows = left_geo.size();
    mgr.set_output_item_values_total_number(1, rows * 9);
    mgr.set_output_row_size(rows);
    for (int64_t i = 0; i < rows; ++i) {
      row_id[i] = i;
      if (valid[static_cast<size_t>(i)] && !cugeo_tf_detail::cursor_geo_is_null(left_geo, i) &&
          !cugeo_tf_detail::cursor_geo_is_null(right_geo, i) &&
          !cugeo_tf_detail::bitmap_bit(left_empties, i) &&
          !cugeo_tf_detail::bitmap_bit(right_empties, i)) {
        relate[i] =
            std::string(reinterpret_cast<const char*>(&cells[9 * i]), 9);
      } else {
        relate.setNull(i);
      }
    }
    return rows;
  } catch (const std::exception& e) {
    return mgr.ERROR_MESSAGE(std::string("cuGeo relate bridge: ") + e.what());
  } catch (...) {
    return mgr.ERROR_MESSAGE("cuGeo relate bridge: unknown exception");
  }
}

#endif  // __CUDACC__
