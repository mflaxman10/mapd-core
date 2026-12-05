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

#include "CuGeoPackedColumn.h"
#include "QueryEngine/heavydbTypes.h"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <type_traits>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

// Host-side flatbuffer→GeoArrow marshal, the GeoArrowColumn layout the
// cuGeo bridge consumes, and the G2-B packed-blob wire contract shared by
// the executor's cursor seam (TableFunctionExecutionContext) and the
// cuGeo TFs (CuGeoDistanceTableFunctions).
//
// Packed blob layout — a single contiguous buffer so it can ride the
// existing {int8_t* flatbuffer_, int64_t num_rows_} TF cursor ABI:
//   [0,8)   magic "CUGEOA01"
//   [8,12)  int32 family (GeoArrowFamily)
//   [12,16) int32 depth
//   [16,24) int64 rows
//   [24,32) int64 coords_count (doubles)
//   [32,56) int64 offsets_count[3]
//   [56,64) int64 validity_bytes
//   [64,72) int64 empties_bytes
//   [72,..) payload: coords f64 | offsets int32 × depth | validity | empties
// Header is 72 bytes so coords land 8-aligned when the blob is 8-aligned.
namespace cugeo_tf_detail {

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
// Two modes: owning (vectors filled by column_to_geoarrow's marshal) or
// borrowed (pointer views into a packed blob set by geoarrow_adopt). When
// coords_b is non-null the views win; readers must use the *_data()/
// *_size() accessors, never the vectors directly.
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

  // Borrowed views into a packed blob.
  const double* coords_b{nullptr};
  int64_t coords_n{0};
  const int32_t* offs_b[3]{nullptr, nullptr, nullptr};
  int64_t offs_n[3]{0, 0, 0};
  const uint8_t* validity_b{nullptr};
  int64_t validity_n{0};
  const uint8_t* empties_b{nullptr};

  const double* coords_data() const { return coords_b ? coords_b : coords.data(); }
  size_t coords_size() const {
    return coords_b ? static_cast<size_t>(coords_n) : coords.size();
  }
  const int32_t* offsets_data(const int level) const {
    return offs_b[level] ? offs_b[level] : level_offsets[level].data();
  }
  size_t offsets_size(const int level) const {
    return offs_b[level] ? static_cast<size_t>(offs_n[level])
                         : level_offsets[level].size();
  }
  int32_t offsets_last(const int level) const {
    return offsets_data(level)[offsets_size(level) - 1];
  }
  const uint8_t* validity_data() const {
    return validity_b ? validity_b : validity.data();
  }
  size_t validity_size() const {
    return validity_b ? static_cast<size_t>(validity_n) : validity.size();
  }
  bool is_valid(const int64_t row) const {
    return (validity_data()[static_cast<size_t>(row) / 8] >> (row % 8)) & 1;
  }

  const uint8_t* empties_data() const {
    return empties_b ? empties_b : empties.data();
  }
  size_t empties_size() const {
    return empties_b ? static_cast<size_t>((rows + 7) / 8) : empties.size();
  }
  bool is_empty(const int64_t row) const {
    return (empties_data()[static_cast<size_t>(row) / 8] >> (row % 8)) & 1;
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

// G2-A counting pass: element/point totals for one geometry row so the
// column buffers can be reserved once instead of growing via doubling.
// Header-only reads — getRawBuffer/size() read flatbuffer metadata; no
// coordinate copies or decompression happen here.
struct GeoArrowRowCounts {
  int64_t points{0};          // leaf vertex count (before ring closing)
  int64_t parts[3]{0, 0, 0};  // element count per nested level
};

inline void geoarrow_count_leaf(GeoArrowRowCounts& n,
                                const Geo::GeoNestedArray<Geo::Point2D>& leaf) {
  int8_t* values;
  int64_t count;
  size_t value_size;
  bool is_null;
  leaf.getRawBuffer(values, count, value_size, is_null);
  if (!is_null && count > 0) {
    n.points += count;
  }
}

inline void geoarrow_count_row(GeoArrowRowCounts& n, const Geo::Point2D&) {
  // single vertex — fixed cost, no counting needed
}

inline void geoarrow_count_row(GeoArrowRowCounts& n, const Geo::LineString& line) {
  geoarrow_count_leaf(n, line);
  n.parts[0] += 1;
}

inline void geoarrow_count_row(GeoArrowRowCounts& n,
                               const Geo::MultiPoint& multipoint) {
  geoarrow_count_leaf(n, multipoint);
  n.parts[0] += 1;
}

inline void geoarrow_count_row(GeoArrowRowCounts& n, const Geo::Polygon& polygon) {
  const int64_t nrings = polygon.size();
  for (int64_t i = 0; i < nrings; ++i) {
    geoarrow_count_leaf(n, polygon.getItem(i));
    n.parts[0] += 1;
  }
  n.parts[1] += 1;
}

inline void geoarrow_count_row(GeoArrowRowCounts& n,
                               const Geo::MultiLineString& multiline) {
  const int64_t nlines = multiline.size();
  for (int64_t i = 0; i < nlines; ++i) {
    geoarrow_count_leaf(n, multiline.getItem(i));
    n.parts[0] += 1;
  }
  n.parts[1] += 1;
}

inline void geoarrow_count_row(GeoArrowRowCounts& n,
                               const Geo::MultiPolygon& multipolygon) {
  const int64_t npolys = multipolygon.size();
  for (int64_t i = 0; i < npolys; ++i) {
    const auto polygon = multipolygon.getItem(i);
    const int64_t nrings = polygon.size();
    for (int64_t j = 0; j < nrings; ++j) {
      geoarrow_count_leaf(n, polygon.getItem(j));
      n.parts[0] += 1;
    }
    n.parts[1] += 1;
  }
  n.parts[2] += 1;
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

// Packed-blob codec (layout documented at the top of this file).
inline constexpr char kGeoArrowPackedMagic[8] = {'C', 'U', 'G', 'E', 'O', 'A', '0', '1'};
inline constexpr size_t kGeoArrowPackedHeaderSize = 72;

inline bool geoarrow_is_packed(const int8_t* buf) {
  return buf != nullptr &&
         std::memcmp(buf, kGeoArrowPackedMagic, sizeof(kGeoArrowPackedMagic)) == 0;
}

template <typename T>
inline void pack_scalar(int8_t*& dst, const T value) {
  std::memcpy(dst, &value, sizeof(T));
  dst += sizeof(T);
}

template <typename T>
inline T unpack_scalar(const int8_t*& src) {
  T value;
  std::memcpy(&value, src, sizeof(T));
  src += sizeof(T);
  return value;
}

inline size_t geoarrow_packed_size(const GeoArrowColumn& c) {
  size_t size = kGeoArrowPackedHeaderSize + c.coords_size() * sizeof(double) +
                c.validity_size() + c.empties_size();
  for (int level = 0; level < c.depth; ++level) {
    size += c.offsets_size(level) * sizeof(int32_t);
  }
  return size;
}

// Serialize a GeoArrowColumn (owning or borrowed) into dst
// (geoarrow_packed_size bytes).
inline void geoarrow_pack(const GeoArrowColumn& c, int8_t* dst) {
  std::memcpy(dst, kGeoArrowPackedMagic, sizeof(kGeoArrowPackedMagic));
  int8_t* p = dst + sizeof(kGeoArrowPackedMagic);
  pack_scalar(p, static_cast<int32_t>(c.family));
  pack_scalar(p, static_cast<int32_t>(c.depth));
  pack_scalar(p, static_cast<int64_t>(c.rows));
  pack_scalar(p, static_cast<int64_t>(c.coords_size()));
  for (int level = 0; level < 3; ++level) {
    pack_scalar(p, static_cast<int64_t>(level < c.depth ? c.offsets_size(level) : 0));
  }
  pack_scalar(p, static_cast<int64_t>(c.validity_size()));
  pack_scalar(p, static_cast<int64_t>(c.empties_size()));
  std::memcpy(p, c.coords_data(), c.coords_size() * sizeof(double));
  p += c.coords_size() * sizeof(double);
  for (int level = 0; level < c.depth; ++level) {
    std::memcpy(p, c.offsets_data(level), c.offsets_size(level) * sizeof(int32_t));
    p += c.offsets_size(level) * sizeof(int32_t);
  }
  std::memcpy(p, c.validity_data(), c.validity_size());
  p += c.validity_size();
  std::memcpy(p, c.empties_data(), c.empties_size());
}

// Borrow a packed blob — the returned column's views point INTO buf; buf
// must outlive the column.
inline GeoArrowColumn geoarrow_adopt(const int8_t* buf) {
  GeoArrowColumn c;
  const int8_t* p = buf + sizeof(kGeoArrowPackedMagic);
  c.family = static_cast<GeoArrowFamily>(unpack_scalar<int32_t>(p));
  c.depth = static_cast<int>(unpack_scalar<int32_t>(p));
  c.rows = unpack_scalar<int64_t>(p);
  c.coords_n = unpack_scalar<int64_t>(p);
  for (int level = 0; level < 3; ++level) {
    c.offs_n[level] = unpack_scalar<int64_t>(p);
  }
  c.validity_n = unpack_scalar<int64_t>(p);
  const int64_t empties_n = unpack_scalar<int64_t>(p);
  c.coords_b = reinterpret_cast<const double*>(p);
  p += c.coords_n * static_cast<int64_t>(sizeof(double));
  for (int level = 0; level < c.depth; ++level) {
    c.offs_b[level] = reinterpret_cast<const int32_t*>(p);
    p += c.offs_n[level] * static_cast<int64_t>(sizeof(int32_t));
  }
  c.validity_b = reinterpret_cast<const uint8_t*>(p);
  p += c.validity_n;
  c.empties_b = reinterpret_cast<const uint8_t*>(p);
  if (empties_n != static_cast<int64_t>((c.rows + 7) / 8)) {
    throw std::runtime_error("cuGeo packed column: corrupt empties bitmap");
  }
  return c;
}

template <typename T>
GeoArrowColumn column_to_geoarrow(const Column<T>& column) {
  // G2-B: the executor's cursor seam may hand us an already-packed GeoArrow
  // blob instead of a flatbuffer — adopt its buffers with zero copies.
  if (geoarrow_is_packed(column.flatbuffer_)) {
    return geoarrow_adopt(column.flatbuffer_);
  }
  using Element = std::decay_t<decltype(std::declval<const Column<T>&>()[0])>;
  GeoArrowColumn result;
  result.family = GeoArrowTraits<Element>::family;
  result.depth = GeoArrowTraits<Element>::depth;
  const int64_t rows = column.size();
  result.rows = rows;
  const size_t bitmap_bytes = static_cast<size_t>((rows + 7) / 8);
  result.validity.assign(bitmap_bytes, 0);
  result.empties.assign(bitmap_bytes, 0);

  // G2-A: counting pass — header-only reads, then size every buffer once.
  // The fill pass below then runs with zero reallocations.
  GeoArrowRowCounts counts;
  for (int64_t row = 0; row < rows; ++row) {
    if (!column.isNull(row)) {
      const auto geom = column[row];
      if (!geometry_is_empty(geom)) {
        geoarrow_count_row(counts, geom);
      }
    }
  }
  if (result.depth == 0) {
    // points occupy a slot per row (nulls push zeros)
    result.coords.reserve(2 * rows);
  } else {
    // +parts[0] slack: polygon rings may gain a closing vertex
    result.coords.reserve(2 * (counts.points + counts.parts[0]));
    for (int level = 0; level < result.depth; ++level) {
      const int64_t elems =
          (level == result.depth - 1) ? rows : counts.parts[level];
      result.level_offsets[level].reserve(elems + 1);
      result.level_offsets[level].push_back(0);
    }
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

// Packed-aware row nullness: on a flatbuffer column this is isNull(); on a
// packed blob the row is SQL NULL ⟺ validity=0 AND empties=0 (empties are
// EMPTY, not NULL). Re-adopting per call is pure pointer arithmetic.
template <typename T>
inline bool cursor_geo_is_null(const Column<T>& column, const int64_t row) {
  if (geoarrow_is_packed(column.flatbuffer_)) {
    const auto adopted = geoarrow_adopt(column.flatbuffer_);
    return !adopted.is_valid(row) && !adopted.is_empty(row);
  }
  return column.isNull(row);
}

// Seam-side dispatch: marshal one flatbuffer geo column to GeoArrowColumn
// by type. Used by TableFunctionExecutionContext to pack the blob the TF
// will adopt.
inline GeoArrowColumn flatbuffer_column_to_geoarrow(const SQLTypeInfo& ti,
                                                    const int8_t* col_buf,
                                                    const int64_t num_rows) {
  int8_t* buf = const_cast<int8_t*>(col_buf);
  // The geo Column specializations are aggregates (the nested families
  // derive from flatbuffer::Column with no declared ctor), so the base
  // subobject needs its own braces.
  switch (ti.get_type()) {
    case kPOINT:
      return column_to_geoarrow(Column<GeoPoint>{buf, num_rows});
    case kLINESTRING:
      return column_to_geoarrow(Column<GeoLineString>{{buf, num_rows}});
    case kMULTIPOINT:
      return column_to_geoarrow(Column<GeoMultiPoint>{{buf, num_rows}});
    case kMULTILINESTRING:
      return column_to_geoarrow(Column<GeoMultiLineString>{{buf, num_rows}});
    case kPOLYGON:
      return column_to_geoarrow(Column<GeoPolygon>{{buf, num_rows}});
    case kMULTIPOLYGON:
      return column_to_geoarrow(Column<GeoMultiPolygon>{{buf, num_rows}});
    default:
      throw std::runtime_error("cuGeo packed columns: unsupported geo type " +
                               ti.get_type_name());
  }
}

}  // namespace cugeo_tf_detail

#endif
