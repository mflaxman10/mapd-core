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
// LineString joins the domain upstream (agent/1-widen-relate-admission):
// Point/LineString pairs can genuinely cross (point on the line's
// interior). Same-dim pairs still need upstream widening; mask selection
// will then have to read both row families, not just the operand order.
constexpr std::array<uint8_t, 9> kCugeoRelateCrossesLowHigh{
    14, 15, 14, 15, 15, 15, 15, 15, 15};
constexpr std::array<uint8_t, 9> kCugeoRelateCrossesHighLow{
    14, 15, 15, 14, 15, 15, 15, 15, 15};
template <typename TL>
constexpr const std::array<uint8_t, 9>& relate_crosses_mask() {
  if constexpr (std::is_same_v<TL, GeoPoint>) {
    return kCugeoRelateCrossesLowHigh;
  }
  return kCugeoRelateCrossesHighLow;
}
// Overlaps T*T***T** — symmetric under operand swap, always FALSE on the
// admitted domain (overlaps needs equal nonzero dimensions).
constexpr std::array<uint8_t, 9> kCugeoRelateOverlaps{
    14, 15, 14, 15, 15, 15, 14, 15, 15};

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

// An empty point has no columnar encoding (fromWkb only produces the
// multipolygon sentinel for empties), and a zero-size stored point reads
// as NULL, so only nested families need a real emptiness check.
inline bool geometry_is_empty(const Geo::Point2D&) {
  return false;
}

// size() reads the flatbuffer child count directly — no decode needed.
inline bool geometry_is_empty(const Geo::LineString& line) {
  return line.size() == 0;
}

inline bool geometry_is_empty(const Geo::MultiPoint& multipoint) {
  return multipoint.size() == 0;
}

inline bool geometry_is_empty(const Geo::MultiLineString& multiline) {
  return multiline.size() == 0;
}

inline bool geometry_is_empty(const Geo::Polygon& polygon) {
  return polygon.size() == 0;
}

inline bool geometry_is_empty(const Geo::MultiPolygon& multipolygon) {
  const int64_t npolys = multipolygon.size();
  if (npolys == 0) {
    return true;
  }
  if (npolys != 1) {
    return false;
  }
  const auto polygon = multipolygon.getItem(0);
  if (polygon.size() != 1) {
    return false;
  }
  // fromWkb encodes an empty result as MULTIPOLYGON (((0 0,1.2345e-7 0,
  // 0 1.2345e-7))): one polygon, one ring, these exact coordinates. Only
  // decode the single candidate ring — every other shape is cheaply rejected
  // above.
  static const std::vector<double> sentinel = {
      0.0, 0.0, 0.00000012345, 0.0, 0.0, 0.00000012345};
  return polygon.getItem(0).toCoords() == sentinel;
}

enum class GeoArrowFamily {
  Point,
  LineString,
  Polygon,
  MultiPoint,
  MultiLineString,
  MultiPolygon
};

// Host-side GeoArrow marshal — interleaved float64 xy pairs + int32 list
// offsets + top-level validity bitmap, the shape
// cugeo_geometry_cuda_geometry_import_arrow_device reads device-side.
struct GeoArrowColumn {
  GeoArrowFamily family{GeoArrowFamily::Point};
  int depth{0};
  int64_t rows{0};
  std::vector<double> coords;
  std::vector<int32_t> level_offsets[3];
  std::vector<uint8_t> validity;
  // Same empty-row contract as WkbColumn: EMPTY geometries contribute no
  // elements, read as invalid, and produce NULL outputs.
  std::vector<uint8_t> empties;

  bool is_empty(const int64_t row) const {
    return (empties[static_cast<size_t>(row) / 8] >> (row % 8)) & 1;
  }
};

template <typename Geo>
struct GeoArrowTraits;
template <>
struct GeoArrowTraits<Geo::Point2D> {
  static constexpr GeoArrowFamily family = GeoArrowFamily::Point;
  static constexpr int depth = 0;
};
template <>
struct GeoArrowTraits<Geo::LineString> {
  static constexpr GeoArrowFamily family = GeoArrowFamily::LineString;
  static constexpr int depth = 1;
};
template <>
struct GeoArrowTraits<Geo::Polygon> {
  static constexpr GeoArrowFamily family = GeoArrowFamily::Polygon;
  static constexpr int depth = 2;
};
template <>
struct GeoArrowTraits<Geo::MultiPoint> {
  static constexpr GeoArrowFamily family = GeoArrowFamily::MultiPoint;
  static constexpr int depth = 1;
};
template <>
struct GeoArrowTraits<Geo::MultiLineString> {
  static constexpr GeoArrowFamily family = GeoArrowFamily::MultiLineString;
  static constexpr int depth = 2;
};
template <>
struct GeoArrowTraits<Geo::MultiPolygon> {
  static constexpr GeoArrowFamily family = GeoArrowFamily::MultiPolygon;
  static constexpr int depth = 3;
};

inline void geoarrow_row(GeoArrowColumn& c, const Geo::Point2D& point) {
  c.coords.push_back(point.x);
  c.coords.push_back(point.y);
}

// G2: append a leaf row's raw coord span straight into c.coords — bulk
// insert for uncompressed columns, decompression loop for GEOINT. Skips the
// per-row temp vector + copy that toCoords() allocates. The flatbuffer leaf
// stores nof_values points as 2*count scalars (Geo::decompress_*_coord 3-arg
// form — no SRID transform, same as the toCoords leaf path).
inline void geoarrow_append_coords(GeoArrowColumn& c,
                                   const Geo::GeoNestedArray<Geo::Point2D>& leaf) {
  int8_t* values;
  int64_t n;
  size_t value_size;
  bool is_null;
  leaf.getRawBuffer(values, n, value_size, is_null);
  if (is_null || n <= 0) {
    return;
  }
  const auto* ti = leaf.getTypeInfo();
  if (ti != nullptr && ti->is_geoint()) {
    c.coords.reserve(c.coords.size() + 2 * n);
    for (int64_t i = 0; i < n; ++i) {
      c.coords.push_back(Geo::decompress_x_coord(values, 2 * i, true));
      c.coords.push_back(Geo::decompress_y_coord(values, 2 * i, true));
    }
  } else {
    const double* buf = reinterpret_cast<const double*>(values);
    c.coords.insert(c.coords.end(), buf, buf + 2 * n);
  }
}

// Close the most recently appended ring in place: the SDK requires XY-closed
// rings; heavydb rings are open (the closing vertex is implied), so append the
// ring's first vertex when it does not repeat at the end. `start` is the
// coords index where the ring began.
inline void geoarrow_close_appended_ring(GeoArrowColumn& c, const size_t start) {
  const size_t n = (c.coords.size() - start) / 2;
  if (n > 0 && (c.coords[start] != c.coords[c.coords.size() - 2] ||
                c.coords[start + 1] != c.coords[c.coords.size() - 1])) {
    c.coords.push_back(c.coords[start]);
    c.coords.push_back(c.coords[start + 1]);
  }
}

// Append one ring (a LineString leaf) + closing vertex + its offsets entry.
inline void geoarrow_append_ring(GeoArrowColumn& c, const Geo::LineString& ring) {
  const size_t start = c.coords.size();
  geoarrow_append_coords(c, ring);
  geoarrow_close_appended_ring(c, start);
  c.level_offsets[0].push_back(static_cast<int32_t>(c.coords.size() / 2));
}

inline void geoarrow_row(GeoArrowColumn& c, const Geo::LineString& line) {
  geoarrow_append_coords(c, line);
  c.level_offsets[0].push_back(static_cast<int32_t>(c.coords.size() / 2));
}

inline void geoarrow_row(GeoArrowColumn& c, const Geo::MultiPoint& multipoint) {
  geoarrow_append_coords(c, multipoint);
  c.level_offsets[0].push_back(static_cast<int32_t>(c.coords.size() / 2));
}

inline void geoarrow_row(GeoArrowColumn& c, const Geo::Polygon& polygon) {
  const int64_t nrings = polygon.size();
  for (int64_t i = 0; i < nrings; ++i) {
    geoarrow_append_ring(c, polygon.getItem(i));
  }
  c.level_offsets[1].push_back(static_cast<int32_t>(c.level_offsets[0].size() - 1));
}

inline void geoarrow_row(GeoArrowColumn& c, const Geo::MultiLineString& multiline) {
  const int64_t nlines = multiline.size();
  for (int64_t i = 0; i < nlines; ++i) {
    geoarrow_append_coords(c, multiline.getItem(i));
    c.level_offsets[0].push_back(static_cast<int32_t>(c.coords.size() / 2));
  }
  c.level_offsets[1].push_back(static_cast<int32_t>(c.level_offsets[0].size() - 1));
}

inline void geoarrow_row(GeoArrowColumn& c, const Geo::MultiPolygon& multipolygon) {
  const int64_t npolys = multipolygon.size();
  for (int64_t i = 0; i < npolys; ++i) {
    const auto polygon = multipolygon.getItem(i);
    const int64_t nrings = polygon.size();
    for (int64_t j = 0; j < nrings; ++j) {
      geoarrow_append_ring(c, polygon.getItem(j));
    }
    c.level_offsets[1].push_back(static_cast<int32_t>(c.level_offsets[0].size() - 1));
  }
  c.level_offsets[2].push_back(static_cast<int32_t>(c.level_offsets[1].size() - 1));
}

// A NULL row contributes no elements; only the top-level mark advances
// (the row's element range is empty).
inline void geoarrow_null(GeoArrowColumn& c) {
  switch (c.depth) {
    case 0:
      // fixed_size_list children occupy slots even for null rows.
      c.coords.push_back(0.0);
      c.coords.push_back(0.0);
      break;
    case 1:
      c.level_offsets[0].push_back(static_cast<int32_t>(c.coords.size() / 2));
      break;
    case 2:
      c.level_offsets[1].push_back(static_cast<int32_t>(c.level_offsets[0].size() - 1));
      break;
    case 3:
      c.level_offsets[2].push_back(static_cast<int32_t>(c.level_offsets[1].size() - 1));
      break;
    default:
      break;
  }
}

template <typename T>
GeoArrowColumn column_to_geoarrow(const Column<T>& column) {
  using Element = std::decay_t<decltype(std::declval<const Column<T>&>()[0])>;
  GeoArrowColumn result;
  result.family = GeoArrowTraits<Element>::family;
  result.depth = GeoArrowTraits<Element>::depth;
  const int64_t rows = column.size();
  result.rows = rows;
  const size_t bitmap_bytes = static_cast<size_t>((rows + 7) / 8);
  result.validity.assign(bitmap_bytes, 0);
  result.empties.assign(bitmap_bytes, 0);
  for (int level = 0; level < result.depth; ++level) {
    result.level_offsets[level].push_back(0);
  }
  for (int64_t row = 0; row < rows; ++row) {
    if (!column.isNull(row)) {
      const auto geom = column[row];
      if (geometry_is_empty(geom)) {
        result.empties[static_cast<size_t>(row) / 8] |=
            static_cast<uint8_t>(1u << (row % 8));
        geoarrow_null(result);
      } else {
        result.validity[static_cast<size_t>(row) / 8] |=
            static_cast<uint8_t>(1u << (row % 8));
        geoarrow_row(result, geom);
        if (result.coords.size() / 2 > std::numeric_limits<int32_t>::max()) {
          throw std::runtime_error("cuGeo GeoArrow coords exceed int32 offsets");
        }
      }
    } else {
      geoarrow_null(result);
    }
  }
  return result;
}

inline bool input_format_is_wkb() {
  static const bool wkb = [] {
    const char* env = std::getenv("CUGEO_INPUT_FORMAT");
    return env != nullptr && std::string(env) == "wkb";
  }();
  return wkb;
}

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
  TL=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_contains__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_within__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_covers__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_coveredby__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_touches__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_disjoint__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_equals__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_equals__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoLineString, GeoPolygon, GeoMultiPolygon],
  TR=[GeoPoint]

  UDTF: tf_cugeo_st_crosses__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_crosses__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoLineString, GeoPolygon, GeoMultiPolygon],
  TR=[GeoPoint]

  UDTF: tf_cugeo_st_overlaps__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoPoint],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_overlaps__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<bool> result,
  TL=[GeoLineString, GeoPolygon, GeoMultiPolygon],
  TR=[GeoPoint]

  UDTF: tf_cugeo_st_relate__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<TextEncodingNone> relate,
  TL=[GeoPoint],
  TR=[GeoPoint, GeoLineString, GeoPolygon, GeoMultiPolygon]

  UDTF: tf_cugeo_st_relate__cpu_template(TableFunctionManager mgr,
  Cursor<Column<TL> left_geo, Column<TR> right_geo> geoms) ->
  Column<int64_t> row_id, Column<TextEncodingNone> relate,
  TL=[GeoLineString, GeoPolygon, GeoMultiPolygon],
  TR=[GeoPoint]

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
      if (valid[static_cast<size_t>(i)] && !left_geo.isNull(i) &&
          !right_geo.isNull(i) &&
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
    int32_t status;
    if (cugeo_tf_detail::input_format_is_wkb()) {
      const auto left = cugeo_tf_detail::column_to_wkb(left_geo);
      const auto right = cugeo_tf_detail::column_to_wkb(right_geo);
      left_empties = left.empties;
      right_empties = right.empties;
      status = cugeo_tf_detail::evaluate_region_pairs(
          left, right, operation, booleans, valid, error);
    } else {
      const auto left = cugeo_tf_detail::column_to_geoarrow(left_geo);
      const auto right = cugeo_tf_detail::column_to_geoarrow(right_geo);
      left_empties = left.empties;
      right_empties = right.empties;
      status = cugeo_tf_detail::evaluate_region_pairs(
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
      if (valid[static_cast<size_t>(i)] && !left_geo.isNull(i) &&
          !right_geo.isNull(i) &&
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
        if (valid[static_cast<size_t>(i)] && !left_geo.isNull(i) &&         \
            !right_geo.isNull(i) &&                                         \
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
                     cugeo_tf_detail::relate_crosses_mask<TL>(),
                     "cuGeo crosses", result)
CUGEO_RELATE_MASK_TF(tf_cugeo_st_overlaps__cpu_template,
                     cugeo_tf_detail::kCugeoRelateOverlaps, "cuGeo overlaps",
                     result)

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
    for (const auto& row : polygons) {
      for (const auto& poly : row) {
        for (const auto& ring : poly) {
          total_points += static_cast<int64_t>(ring.size() / 2);
        }
      }
    }
    mgr.set_output_item_values_total_number(1, total_points);
    mgr.set_output_row_size(rows);
    auto* parts_bytes = reinterpret_cast<int8_t*>(dropped_parts.getPtr());
    for (int64_t i = 0; i < rows; ++i) {
      row_id[i] = i;
      parts_bytes[i] = parts[static_cast<size_t>(i)] ? 1 : 0;
      if (valid[static_cast<size_t>(i)] && !left_geo.isNull(i) &&
          !right_geo.isNull(i) &&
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
      if (valid[static_cast<size_t>(i)] && !left_geo.isNull(i) &&
          !right_geo.isNull(i) &&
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
