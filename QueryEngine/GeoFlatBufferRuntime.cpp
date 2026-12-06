/*
 * Copyright 2026 HEAVY.AI, Inc.
 *
 * Runtime helpers for accessing geospatial columns stored in FlatBuffer
 * layout (temporary/intermediate table columns materialized through
 * ColumnarResults). These let geo extension functions and geo operators
 * consume a geo column flowing through an intermediate result the same
 * way they consume physical columns: per-row (ptr,size) values for each
 * encoding part (coords, ring_sizes/linestring_sizes, poly_rings).
 *
 * Mapping from physical geo column layout to FlatBuffer layout:
 *   - POINT: GeoPointFormatId fixed-size items (2 int32 or 2 double).
 *   - Other geo types: NestedArrayFormatId. getItem(row) yields the
 *     leaf values buffer (coords) plus one sizes buffer per grouping
 *     level. For a column with ndims levels, physical part j
 *     (1-based, after coords) maps to sizes_buffers[ndims - j - 1]:
 *       ndims=1: LINESTRING/MULTIPOINT - coords only
 *       ndims=2: POLYGON/MULTILINESTRING - sizes_buffers[0] = ring/line sizes
 *       ndims=3: MULTIPOLYGON - sizes_buffers[1] = ring_sizes,
 *                                 sizes_buffers[0] = poly_rings
 *   - bounds columns do not exist in this layout; callers emit
 *     (nullptr, 0) and callee bounding-box checks are skipped.
 *
 * Null convention: null items resolve to a nullptr coords pointer, a
 * coords_size of INT32_MIN (the same sentinel array_size_nullable uses
 * for null cells), and empty (nullptr, 0) sizes arrays so iterating
 * implementations see an empty geometry rather than dereferencing null.
 */

#include "Utils/FlatBuffer.h"
#include <cstdint>
#include <cstring>
#include <limits>

namespace {

ALWAYS_INLINE void flatbuffer_geo_item(
    int8_t* flatbuffer,
    const int64_t pos,
    FlatBufferManager::NestedArrayItem<3>& item) {
  FlatBufferManager m{flatbuffer};
  if (m.getItem<3>(pos, item) != FlatBufferManager::Status::Success ||
      item.is_null) {
    item.values = nullptr;
    item.nof_values = 0;
    item.nof_sizes = 0;
    item.is_null = true;
  }
}

// --- Packed "CUGEOA0x" column support (scalar geo reads in 0-copy mode) ---
// Layout mirrors CuGeoPackedColumn.h (the single source of truth); the
// field offsets are replicated here so this runtime TU stays free of the
// STL-heavy light header. CUGEOA02 blobs append one counts section per
// non-top offsets level: counts[l][g] = offs[l][g+1] - offs[l][g],
// ascending l, after empties — the ring_sizes/poly_rings element-count
// arrays geo codegen consumes, delivered as pointers into the blob.
struct PackedGeoHeader {
  int32_t depth{0};
  bool has_counts{false};
  const double* coords{nullptr};
  const int32_t* offs[3]{nullptr, nullptr, nullptr};
  const int32_t* counts[3]{nullptr, nullptr, nullptr};
  const uint8_t* validity{nullptr};
};

template <typename T>
ALWAYS_INLINE T packed_geo_read(const int8_t*& p) {
  T v;
  std::memcpy(&v, p, sizeof(T));
  p += sizeof(T);
  return v;
}

ALWAYS_INLINE bool packed_geo_parse(const int8_t* buf, PackedGeoHeader& h) {
  if (buf == nullptr) {
    return false;
  }
  constexpr char kMagic[7] = {'C', 'U', 'G', 'E', 'O', 'A', '0'};
  for (int i = 0; i < 7; ++i) {
    if (buf[i] != kMagic[i]) {
      return false;
    }
  }
  h.has_counts = (buf[7] == '2');
  if (buf[7] != '1' && buf[7] != '2') {
    return false;
  }
  const int8_t* p = buf + 8;
  p += sizeof(int64_t);  // allocated_size
  p += sizeof(int32_t);  // family
  h.depth = packed_geo_read<int32_t>(p);
  if (h.depth < 0 || h.depth > 3) {
    return false;
  }
  p += sizeof(int64_t);  // rows
  const int64_t coords_n = packed_geo_read<int64_t>(p);
  int64_t offs_n[3];
  for (int l = 0; l < 3; ++l) {
    offs_n[l] = packed_geo_read<int64_t>(p);
  }
  const int64_t validity_n = packed_geo_read<int64_t>(p);
  const int64_t empties_n = packed_geo_read<int64_t>(p);
  h.coords = reinterpret_cast<const double*>(p);
  p += coords_n * static_cast<int64_t>(sizeof(double));
  for (int l = 0; l < h.depth && l < 3; ++l) {
    h.offs[l] = reinterpret_cast<const int32_t*>(p);
    p += offs_n[l] * static_cast<int64_t>(sizeof(int32_t));
  }
  h.validity = reinterpret_cast<const uint8_t*>(p);
  p += validity_n + empties_n;
  if (h.has_counts) {
    for (int l = 0; l + 1 < h.depth && l < 3; ++l) {
      h.counts[l] = reinterpret_cast<const int32_t*>(p);
      p += (offs_n[l] > 0 ? offs_n[l] - 1 : 0) * static_cast<int64_t>(sizeof(int32_t));
    }
  }
  return true;
}

ALWAYS_INLINE bool packed_geo_valid(const PackedGeoHeader& h, const int64_t pos) {
  return h.validity != nullptr &&
         ((h.validity[static_cast<size_t>(pos) / 8] >> (pos % 8)) & 1) != 0;
}

// Row's leaf-group bounds at the innermost offsets level: descend the
// offset chain offs[depth-1] -> offs[0]. After the walk [lo,hi) is the
// row's range at level `stop`; for coords stop=0 (vertex indices).
ALWAYS_INLINE void packed_geo_bounds(const PackedGeoHeader& h,
                                     const int64_t pos,
                                     const int32_t stop,
                                     int64_t& lo,
                                     int64_t& hi) {
  lo = pos;
  hi = pos + 1;
  for (int32_t l = h.depth - 1; l >= stop; --l) {
    lo = static_cast<int64_t>(h.offs[l][lo]);
    hi = static_cast<int64_t>(h.offs[l][hi]);
  }
}

}  // namespace

extern "C" RUNTIME_EXPORT ALWAYS_INLINE int8_t* flatbuffer_geo_coords(
    int8_t* flatbuffer,
    const int64_t pos) {
  PackedGeoHeader packed;
  if (packed_geo_parse(flatbuffer, packed)) {
    if (!packed_geo_valid(packed, pos)) {
      return nullptr;
    }
    if (packed.depth == 0) {
      return reinterpret_cast<int8_t*>(
          const_cast<double*>(packed.coords + 2 * pos));
    }
    int64_t lo, hi;
    packed_geo_bounds(packed, pos, 0, lo, hi);
    return reinterpret_cast<int8_t*>(const_cast<double*>(packed.coords + 2 * lo));
  }
  FlatBufferManager m{flatbuffer};
  if (m.format() == FlatBufferFormat::GeoPointFormatId) {
    const int64_t item_size = m.valueByteSize();
    auto* values = m.get_values();
    if (values == nullptr || item_size <= 0) {
      return nullptr;
    }
    return values + pos * item_size;
  }
  FlatBufferManager::NestedArrayItem<3> item;
  flatbuffer_geo_item(flatbuffer, pos, item);
  return item.values;
}

// Number of coordinate elements (int32 or double components) for the row,
// matching the semantics of `array_size` over a physical coords column.
// Null rows return INT32_MIN, matching `array_size_nullable`.
extern "C" RUNTIME_EXPORT ALWAYS_INLINE int32_t flatbuffer_geo_coords_size(
    int8_t* flatbuffer,
    const int64_t pos,
    const int64_t log2_elem_bytes) {
  PackedGeoHeader packed;
  if (packed_geo_parse(flatbuffer, packed)) {
    if (!packed_geo_valid(packed, pos)) {
      return static_cast<int32_t>(std::numeric_limits<int32_t>::min());
    }
    if (packed.depth == 0) {
      // fixed-size xy pair, reported in element units
      return static_cast<int32_t>(16 >> log2_elem_bytes);
    }
    int64_t lo, hi;
    packed_geo_bounds(packed, pos, 0, lo, hi);
    return static_cast<int32_t>((2 * (hi - lo) * sizeof(double)) >> log2_elem_bytes);
  }
  FlatBufferManager m{flatbuffer};
  if (m.format() == FlatBufferFormat::GeoPointFormatId) {
    return static_cast<int32_t>(m.valueByteSize() >> log2_elem_bytes);
  }
  FlatBufferManager::NestedArrayItem<3> item;
  flatbuffer_geo_item(flatbuffer, pos, item);
  if (item.is_null) {
    return static_cast<int32_t>(std::numeric_limits<int32_t>::min());
  }
  // nof_values counts leaf values of getValueSize() bytes; geo leaves are
  // stored as raw bytes so this is a byte count. Convert to element count.
  const int64_t nof_bytes =
      static_cast<int64_t>(item.nof_values) * m.getValueSize();
  return static_cast<int32_t>(nof_bytes >> log2_elem_bytes);
}

// Grouping array (ring_sizes / linestring_sizes / poly_rings) for the row.
// `level` indexes sizes_buffers as described above.
extern "C" RUNTIME_EXPORT ALWAYS_INLINE int32_t* flatbuffer_geo_sizes(
    int8_t* flatbuffer,
    const int64_t pos,
    const int32_t level) {
  PackedGeoHeader packed;
  if (packed_geo_parse(flatbuffer, packed)) {
    if (!packed_geo_valid(packed, pos) || !packed.has_counts ||
        level > packed.depth - 2) {
      return nullptr;
    }
    int64_t lo, hi;
    packed_geo_bounds(packed, pos, packed.depth - 1 - level, lo, hi);
    return const_cast<int32_t*>(packed.counts[packed.depth - 2 - level] + lo);
  }
  FlatBufferManager::NestedArrayItem<3> item;
  FlatBufferManager m{flatbuffer};
  if (m.format() == FlatBufferFormat::GeoPointFormatId) {
    return nullptr;
  }
  flatbuffer_geo_item(flatbuffer, pos, item);
  if (item.is_null || level >= item.nof_sizes) {
    return nullptr;
  }
  return item.sizes_buffers[level];
}

extern "C" RUNTIME_EXPORT ALWAYS_INLINE int32_t flatbuffer_geo_sizes_count(
    int8_t* flatbuffer,
    const int64_t pos,
    const int32_t level) {
  PackedGeoHeader packed;
  if (packed_geo_parse(flatbuffer, packed)) {
    if (!packed_geo_valid(packed, pos) || !packed.has_counts ||
        level > packed.depth - 2) {
      return 0;
    }
    int64_t lo, hi;
    packed_geo_bounds(packed, pos, packed.depth - 1 - level, lo, hi);
    return static_cast<int32_t>(hi - lo);
  }
  FlatBufferManager::NestedArrayItem<3> item;
  FlatBufferManager m{flatbuffer};
  if (m.format() == FlatBufferFormat::GeoPointFormatId) {
    return 0;
  }
  flatbuffer_geo_item(flatbuffer, pos, item);
  if (item.is_null || level >= item.nof_sizes) {
    return 0;
  }
  return item.sizes_lengths[level];
}
