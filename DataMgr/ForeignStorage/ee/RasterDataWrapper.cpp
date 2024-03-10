/*
 * Copyright 2023 HEAVY.AI, Inc.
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

#include "RasterDataWrapper.h"

#include <gdal.h>
#include <gdal_alg.h>
#include <ogrsf_frmts.h>

#include "Catalog/Catalog.h"
#include "Catalog/ForeignTable.h"
#include "Catalog/SysCatalog.h"
#include "DataMgr/ForeignStorage/FsiChunkUtils.h"
#include "DataMgr/StringNoneEncoder.h"
#include "Geospatial/Compression.h"
#include "Geospatial/GDAL.h"
#include "ImportExport/DelimitedParserUtils.h"
#include "ImportExport/RasterImporter.h"
#include "Shared/import_helpers.h"
#include "Shared/misc.h"
#include "Shared/scope.h"

bool g_raster_logging{false};

using gdal = Geospatial::GDAL;
using ChunkBoundingBox = import_export::RasterImporter::ChunkBoundingBox;
using CoordBuffers = import_export::RasterImporter::CoordBuffers;

namespace foreign_storage {
namespace {
int32_t div_round_up(int32_t x, int32_t y) {
  return (x + y - 1) / y;
}

// Get number of fragments rounded up (how many chunks can we fit into a raster, or how
// many rectangles of one size do we need to cover another rectangle). We may need
// partially filled fragments going both horizontally and vertically.
int32_t how_many_chunks_fit_into_raster(
    const RasterDataWrapper::RasterShape& raster_shape,
    const RasterDataWrapper::ChunkShape& chunk_shape) {
  // How many chunks fit into the raster horiziontally (rounded up).
  const auto num_fragments_by_width = div_round_up(raster_shape.width, chunk_shape.width);
  // How many chunks fit into the raster vertically (rounded up).
  const auto num_fragments_by_height =
      div_round_up(raster_shape.height, chunk_shape.height);
  return num_fragments_by_width * num_fragments_by_height;
}

// A logical POINT column is made up of two physical columns of type POINT and ARRAY.
// POINT is an empty placeholder column whereas ARRAY contains the actual data in a
// fixed-length array of size 2 (lat + lon).  Element size will vary by encoding.
bool is_point_type(const SQLTypes& first_type) {
  return (first_type == kPOINT);
}

bool is_point_type_pair(const SQLTypes& first_type, const SQLTypes& second_type) {
  return (first_type == kPOINT && second_type == kARRAY);
}

// Types that can represent a lat/lon value (non-geo types).
bool is_lat_lon_physical_type(const SQLTypes& type) {
  return (type == kFLOAT || type == kDOUBLE || type == kINT || type == kSMALLINT);
}

bool is_lat_lon_type_pair_compatible(const SQLTypes& first_type,
                                     const SQLTypes& second_type) {
  return (first_type == second_type && is_lat_lon_physical_type(first_type));
}

bool is_angle_type(const SQLTypes& type) {
  return (type == kFLOAT);
}

void validate_int_option(const ForeignTable& foreign_table,
                         const std::string& option_key) {
  std::string table_name = foreign_table.tableName;
  auto option = foreign_table.getOption(option_key);
  if (!option.has_value()) {
    throw RasterDataWrapper::InvalidIntOptionException(table_name, option_key, "");
  }
  auto value = option.value();
  try {
    if (std::stoi(value) < 1) {
      throw RasterDataWrapper::InvalidIntOptionException(table_name, option_key, value);
    }
  } catch (const std::invalid_argument& e) {
    throw RasterDataWrapper::InvalidIntOptionException(table_name, option_key, value);
  }
}

template <class T>
void replace_raster_nulls(int8_t* byte_buffer,
                          const int num_pixels,
                          const double null_value) {
  auto raster_null = static_cast<T>(null_value);
  const auto null_val = std::is_floating_point<T>::value ? inline_fp_null_value<T>()
                                                         : inline_int_null_value<T>();
  if (raster_null != null_val) {
    auto typed_buf = reinterpret_cast<T*>(byte_buffer);
    for (auto idx = 0; idx < num_pixels; idx++) {
      if (auto& value = typed_buf[idx]; value == raster_null) {
        value = null_val;
      }
    }
  }
}

void replace_raster_nulls(int8_t* byte_buffer,
                          const int num_pixels,
                          const double null_value,
                          const SQLTypes& type) {
  if (type == kTINYINT) {
    replace_raster_nulls<int8_t>(byte_buffer, num_pixels, null_value);
  } else if (type == kSMALLINT) {
    replace_raster_nulls<int16_t>(byte_buffer, num_pixels, null_value);
  } else if (type == kINT) {
    replace_raster_nulls<int32_t>(byte_buffer, num_pixels, null_value);
  } else if (type == kBIGINT) {
    replace_raster_nulls<int64_t>(byte_buffer, num_pixels, null_value);
  } else if (type == kFLOAT) {
    replace_raster_nulls<float_t>(byte_buffer, num_pixels, null_value);
  } else if (type == kDOUBLE) {
    replace_raster_nulls<double_t>(byte_buffer, num_pixels, null_value);
  } else {
    UNREACHABLE() << "Unsupported pixel type: " << type;
  }
}

std::vector<UnprojectedPoint> get_boarder_points(const ChunkBoundingBox& chunk_box) {
  const auto& [x_start, y_start, chunk_width, chunk_height, num_pixels] = chunk_box;
  std::vector<UnprojectedPoint> points;
  points.reserve((chunk_width + chunk_height) * 2);
  // top/bottom boarder
  for (auto x = x_start; x < x_start + chunk_width; ++x) {
    points.emplace_back(x, y_start);
    points.emplace_back(x, y_start + chunk_height - 1);
  }
  // left/right boarder.
  for (auto y = y_start; y < y_start + chunk_height; ++y) {
    points.emplace_back(x_start, y);
    points.emplace_back(x_start + chunk_width - 1, y);
  }
  return points;
}

ChunkKey make_data_key(const SQLTypeInfo& type,
                       int32_t db,
                       int32_t table,
                       int32_t col,
                       int32_t frag) {
  return type.is_varlen_indeed() ? ChunkKey{db, table, col, frag, 1}
                                 : ChunkKey{db, table, col, frag};
}

// For some updates we only want to write data to the buffer without updating the metadata
// or performing validation, so we skip the encoder and write directly to the buffer.
template <typename T>
void append_buffer_skip_metadata_update(AbstractBuffer* buffer,
                                        T* input,
                                        size_t num_elems) {
  // 'input' *should* be a const reference.  Update this when we fix the
  // AbstractBuffer::append() interface.
  buffer->append(reinterpret_cast<int8_t*>(input), num_elems * sizeof(T));
}

template <typename T>
void append_buffer_skip_metadata_update(AbstractBuffer* buffer, std::vector<T>& input) {
  append_buffer_skip_metadata_update(buffer, input.data(), input.size());
}

// Appends to the buffer through the encoder so that we do validation and metadata
// updates.
void append_buffer(AbstractBuffer* buffer,
                   std::shared_ptr<ChunkMetadata>& meta_out,
                   int8_t* input_buf,
                   const int32_t num_elems,
                   const SQLTypeInfo& type) {
  // 'input_buf' *should* be a const reference.  Update this when we fix the
  // AbstractBuffer::append() interface.
  buffer->getEncoder()->appendData(input_buf, num_elems, type);
  buffer->getEncoder()->getMetadata(meta_out);
}

std::shared_ptr<ChunkMetadata> create_default_metadata(const SQLTypeInfo& type,
                                                       size_t num_elements) {
  ForeignStorageBuffer empty_buffer;
  empty_buffer.initEncoder(type);
  auto chunk_metadata = empty_buffer.getEncoder()->getMetadata(type);
  chunk_metadata->numElements = num_elements;
  chunk_metadata->chunkStats.has_nulls = true;  // Unknown, so default to true.
  if (!type.is_varlen_indeed()) {
    chunk_metadata->numBytes = type.get_size() * num_elements;
  }

  return chunk_metadata;
}
}  // namespace

const std::set<std::string_view> RasterDataWrapper::supported_table_options_{
    FILE_PATH_KEY,
    RASTER_WIDTH_KEY,
    RASTER_HEIGHT_KEY,
    RASTER_POINT_ANGLE_KEY};

const std::set<std::string_view> RasterDataWrapper::supported_user_mapping_options_{};

RasterDataWrapper::RasterDataWrapper()
    : db_id_{-1}, foreign_table_{nullptr}, user_mapping_{nullptr} {}

RasterDataWrapper::RasterDataWrapper(const int db_id,
                                     const ForeignTable* foreign_table,
                                     const UserMapping* user_mapping)
    : db_id_{db_id}, foreign_table_{foreign_table}, user_mapping_{user_mapping} {
  // Dummy checks to disable unused warning for now.
  CHECK(user_mapping_ == nullptr || user_mapping != nullptr);
}

void RasterDataWrapper::initializeChunkBoundingBoxes(const RasterShape& raster_shape,
                                                     const ChunkShape& chunk_shape,
                                                     int32_t num_fragments) {
  const auto [raster_width, raster_height] = raster_shape;
  const auto [chunk_width, chunk_height] = chunk_shape;
  chunk_bounding_boxes_.clear();
  chunk_bounding_boxes_.reserve(num_fragments);
  // The last fragment in each row/column may be smaller than the others if the raster
  // size and the chunk size are not exact multiples, so we need to re-calculate the
  // width/height for these custom fragment sizes.
  const int32_t width_in_frags = div_round_up(raster_width, chunk_width);
  for (int32_t frag = 0; frag < num_fragments; ++frag) {
    const int32_t x = (frag % width_in_frags) * chunk_width,
                  y = (frag / width_in_frags) * chunk_height,
                  width = std::min(raster_width - x, chunk_width),
                  height = std::min(raster_height - y, chunk_height);
    chunk_bounding_boxes_.emplace_back(ChunkBoundingBox(x, y, width, height));
  }
}

void RasterDataWrapper::validatePointColumnTypes(
    const std::list<ColumnDescriptor>& columns,
    const ForeignTable* foreign_table) {
  CHECK(foreign_table);
  // First two physical columns MUST represent a point.  This can either by a logical
  // POINT column, or two lat/lon columns of appropriate types.
  if (columns.size() < 1) {
    throw ColumnTypeMismatchException(
        "A raster table must contain at least one column for point representation: "
        "(Table '" +
        foreign_table->tableName + "' only has " + to_string(columns.size()) +
        " columns.");
  }

  auto it = columns.begin();
  const auto& first_col_type = it->columnType.get_type();
  if (columns.size() < 2) {
    if (!is_point_type(first_col_type)) {
      throw ColumnTypeMismatchException(
          "The first column(s) of a Raster Table must be of type POINT, or lon/lat "
          "(matching columns of type INT/SMALLINT/FLOAT/DOUBLE).  (Table '" +
          foreign_table->tableName + "' only has one column of type '" +
          toString(first_col_type) + "'");
    }
  }

  const auto& second_col_type = (++it)->columnType.get_type();
  if (!is_point_type(first_col_type) &&
      !is_lat_lon_type_pair_compatible(first_col_type, second_col_type)) {
    throw ColumnTypeMismatchException(
        "The first column of a Raster Table must be of type POINT, or lon/lat "
        "(matching columns of type INT/SMALLINT/FLOAT/DOUBLE).  (Table '" +
        foreign_table->tableName + "' with columns: '" + toString(first_col_type) +
        "', '" + toString(second_col_type) + "'");
  }
}

void RasterDataWrapper::validateComputeAngleColumnType(
    const std::list<ColumnDescriptor>& columns,
    const ForeignTable* foreign_table) {
  CHECK(foreign_table);
  // If the table has a compute angle, then it MUST be represented by the third physical
  // column as a float (which may be the second logical column if the first is a POINT).
  if (foreign_table->getOptionAsBool(RASTER_POINT_ANGLE_KEY)) {
    auto it = columns.begin();
    const auto& first_col_type = it->columnType.get_type();
    size_t angle_col_idx = is_point_type(first_col_type) ? 2 : 3;
    // The compute_angle option was specified, so we should expect the third physical
    // column to be an angle column.
    if (columns.size() < angle_col_idx) {
      throw ColumnTypeMismatchException("Raster Table '" + foreign_table->tableName +
                                        "' has a compute angle specified and requires at "
                                        "least " +
                                        std::to_string(angle_col_idx) +
                                        " columns but only has " +
                                        to_string(columns.size()) + ".");
    }
    it++;
    if (angle_col_idx == 3) {
      it++;
    }
    const auto& angle_type = it->columnType.get_type();
    if (!is_angle_type(angle_type)) {
      throw ColumnTypeMismatchException(
          "Raster Table '" + foreign_table->tableName + " with '" +
          RASTER_POINT_ANGLE_KEY +
          "'  expects a compute angle column of "
          "type FLOAT after the lon/lat column(s).  Column type is '" +
          toString(angle_type) + "'.");
    }
  }
}

std::pair<ProjectedPoint, ProjectedPoint> RasterDataWrapper::getPointChunkMinMax(
    const ChunkBoundingBox& chunk_box) const {
  ProjectedLon lon_min = std::numeric_limits<double_t>::max(),
               lon_max = std::numeric_limits<double_t>::lowest();
  ProjectedLat lat_min = std::numeric_limits<double_t>::max(),
               lat_max = std::numeric_limits<double_t>::lowest();
  const auto boarder_points = get_boarder_points(chunk_box);
  for (const auto& [x, y] : boarder_points) {
    const auto& [dx, dy] = raster_importer_.getProjectedPixelCoord(0, x, y);
    lon_min = std::min(dx, lon_min);
    lon_max = std::max(dx, lon_max);
    lat_min = std::min(dy, lat_min);
    lat_max = std::max(dy, lat_max);
  }
  return {{lon_min, lat_min}, {lon_max, lat_max}};
}

std::pair<std::shared_ptr<ChunkMetadata>, std::shared_ptr<ChunkMetadata>>
RasterDataWrapper::createPointChunkMetadata(const ChunkKey& first_key,
                                            const SQLTypeInfo& first_type,
                                            const ChunkKey& second_key,
                                            const SQLTypeInfo& second_type) const {
  CHECK_EQ(first_key[CHUNK_KEY_DB_IDX], second_key[CHUNK_KEY_DB_IDX]);
  CHECK_EQ(first_key[CHUNK_KEY_TABLE_IDX], second_key[CHUNK_KEY_TABLE_IDX]);
  CHECK_EQ(first_key[CHUNK_KEY_FRAGMENT_IDX], second_key[CHUNK_KEY_FRAGMENT_IDX]);

  const auto frag_id = first_key[CHUNK_KEY_FRAGMENT_IDX];
  const auto chunk_box = chunk_bounding_boxes_.at(frag_id);
  const auto num_pixels = chunk_box.num_pixels;

  if (first_type.get_type() == kPOINT) {
    CHECK_EQ(second_type.get_type(), kARRAY);
    // Virtual point column is empty except for some basic metadata.  We should never
    // populate this metadata beyond placeholder.
    // Array metadata for our point data (geospatial encoding) is not useful.
    // Specifically, because we encode each lat/lon value as an array of TINYINT our
    // metadata values represent 1-byte sections of actual values.  Keep it for now, but
    // discourage this type for efficiency since we can't effectively filter on these
    // types.
    return {get_placeholder_metadata(first_type, num_pixels),
            get_placeholder_metadata(second_type, num_pixels)};
  } else if (first_type.get_type() == kDOUBLE) {
    CHECK_EQ(first_type.get_type(), second_type.get_type());
    const auto [min_point, max_point] = getPointChunkMinMax(chunk_box);
    const auto& [lon_min, lat_min] = min_point;
    const auto& [lon_max, lat_max] = max_point;
    return {std::make_shared<ChunkMetadata>(ChunkMetadata(
                first_type,
                num_pixels * first_type.get_size(),
                num_pixels,
                ChunkStats{{.doubleval = lon_min}, {.doubleval = lon_max}, false})),
            std::make_shared<ChunkMetadata>(ChunkMetadata(
                second_type,
                num_pixels * second_type.get_size(),
                num_pixels,
                ChunkStats{{.doubleval = lat_min}, {.doubleval = lat_max}, false}))};
  } else {
    UNREACHABLE() << "Unknown point type: " << first_type;
    return {};
  }
}

void RasterDataWrapper::initializeMetadataMap(int32_t num_fragments) {
  CHECK(foreign_table_);
  CHECK_GE(cds_.size(), 2U);
  // First two columns (lat/lon) are calculated together, so hangle them specially outside
  // of the loop.
  const auto &first_col = cds_.at(0), &second_col = cds_.at(1);
  const auto &first_type = first_col->columnType, &second_type = second_col->columnType;
  for (int32_t frag_idx = 0; frag_idx < num_fragments; ++frag_idx) {
    // Only data keys have metadata.
    const auto first_key =
        make_data_key(first_type, db_id_, foreign_table_->tableId, 1, frag_idx);
    const auto second_key =
        make_data_key(second_type, db_id_, foreign_table_->tableId, 2, frag_idx);
    auto [first_meta, second_meta] =
        createPointChunkMetadata(first_key, first_type, second_key, second_type);
    cacheMetadata(first_key, first_meta);
    cacheMetadata(second_key, second_meta);
  }

  // All other columns (including compute angle, if present) can be handled normally with
  // default metadata (technically correct, but pessimistic metadata).
  for (int32_t col_idx = 2; col_idx < static_cast<int32_t>(cds_.size()); ++col_idx) {
    const auto& type = cds_.at(col_idx)->columnType;
    for (int32_t frag_idx = 0; frag_idx < num_fragments; ++frag_idx) {
      const auto num_pixels = chunk_bounding_boxes_.at(frag_idx).num_pixels;
      const auto data_key =
          make_data_key(type, db_id_, foreign_table_->tableId, col_idx + 1, frag_idx);
      cacheMetadata(data_key, create_default_metadata(type, num_pixels));
    }
  }
}

void RasterDataWrapper::initializeColumns() {
  CHECK(foreign_table_);
  auto cds =
      Catalog_Namespace::SysCatalog::instance()
          .getCatalog(db_id_)
          ->getAllColumnMetadataForTable(foreign_table_->tableId, false, false, true);

  std::stringstream ss;
  for (const auto& cd : cds) {
    cds_.emplace_back(cd);
    if (g_raster_logging) {
      ss << "  " << cd->toString() << "\n";
    }
  }
  LOG_IF(INFO, g_raster_logging) << "Foreign table columns:\n" << ss.str();

  num_point_columns_ = hasComputeAngle() ? 3 : 2;

  // These should have been validated during table creation, so we assert they are true
  // here for internal representations.
  CHECK_GE(static_cast<int32_t>(cds_.size()), num_point_columns_);
  const auto& first_col_type = cds_.at(0)->columnType.get_type();
  const auto& second_col_type = cds_.at(1)->columnType.get_type();
  CHECK(is_point_type_pair(first_col_type, second_col_type) ||
        is_lat_lon_type_pair_compatible(first_col_type, second_col_type));
  if (hasComputeAngle()) {
    const auto& angle_col_type = cds_.at(2)->columnType.get_type();
    CHECK(is_angle_type(angle_col_type));
  }
}

void RasterDataWrapper::populateChunkMetadata(
    ChunkMetadataVector& chunk_metadata_vector) {
  const ChunkShape chunk_shape{getChunkWidth(), getChunkHeight()};

  LOG_IF(INFO, g_raster_logging) << "chunk_width = " << chunk_shape.width
                                 << ", chunk_height = " << chunk_shape.height
                                 << " raster_point_compute_angle = " << hasComputeAngle();

  // Needs a list of columns and will identify which of them are point vs band columns.
  initializeColumns();

  // TODO(Misiu): Multiple files.
  // TODO(Misiu): Point transform (currently assumes auto).
  // TODO(Misiu): Filtering.
  try {
    raster_importer_.detect(getFilePath(),
                            "",  // specified band names
                            "",  // specified band dimensions
                            getPointType(),
                            import_export::RasterImporter::PointTransform::kAuto,
                            hasComputeAngle(),
                            true,  // throw on error
                            {}     // metadata column info
    );

    // TODO(Misiu): Single thread for now.
    // This doesn't import band data, it's loading things like transformation functions
    // which we will need to generate point data.
    size_t max_threads{1};
    raster_importer_.import(max_threads, true);
  } catch (const std::runtime_error& e) {
    throw ForeignStorageException(e.what());
  }

  if (g_raster_logging) {
    const auto point_names_and_sql_types = raster_importer_.getPointNamesAndSQLTypes();
    const auto band_names_and_types = raster_importer_.getBandNamesAndSQLTypes();
    std::stringstream ss;
    ss << "col names and sql types in raster file:\n";
    for (const auto& names_and_sql_types :
         {point_names_and_sql_types, band_names_and_types}) {
      for (const auto& [col_name, sql_type] : names_and_sql_types) {
        ss << "  " << col_name << ": " << sql_type << "\n";
      }
    }
    LOG_IF(INFO, g_raster_logging) << ss.str();
  }

  const auto raster_shape = getRasterShape();

  LOG_IF(INFO, g_raster_logging)
      << "num_pixels_per_chunk = " << chunk_shape.getNumPixels() << ", "
      << "raster_num_pixels = " << raster_shape.getNumPixels();

  const auto num_fragments = how_many_chunks_fit_into_raster(raster_shape, chunk_shape);
  initializeChunkBoundingBoxes(raster_shape, chunk_shape, num_fragments);

  initializeMetadataMap(num_fragments);

  // Copy the output.
  for (const auto& [key, metadata] : chunk_metadata_map_) {
    chunk_metadata_vector.emplace_back(std::make_pair(key, metadata));
  }
}

void RasterDataWrapper::populateChunkBuffers(const ChunkToBufferMap& required_buffers,
                                             const ChunkToBufferMap& optional_buffers,
                                             AbstractBuffer* delete_buffer) {
  for (const auto& [key, buffer] : required_buffers) {
    if (is_varlen_index_key(key)) {
      // There is nothing to be done to populate index keys.
      continue;
    }

    if (const auto col_id = key[CHUNK_KEY_COLUMN_IDX]; isPointColumn(col_id)) {
      importPointChunk(buffer, key);
    } else {
      importBandChunk(buffer, key);
    }
  }
}

ChunkMetadataVector RasterDataWrapper::getCurrentMetadata() const {
  ChunkMetadataVector meta_vec;
  for (auto [key, meta] : chunk_metadata_map_) {
    meta_vec.emplace_back(std::make_pair(key, meta));
  }
  return meta_vec;
}

std::string RasterDataWrapper::getSerializedDataWrapper() const {
  return "";
}

void RasterDataWrapper::restoreDataWrapperInternals(
    const std::string& file_path,
    const ChunkMetadataVector& chunk_metadata) {}

bool RasterDataWrapper::isRestored() const {
  return false;
}

void RasterDataWrapper::validateSchema(const std::list<ColumnDescriptor>& columns,
                                       const ForeignTable* foreign_table) const {
  validatePointColumnTypes(columns, foreign_table);
  validateComputeAngleColumnType(columns, foreign_table);
}

void RasterDataWrapper::validateServerOptions(const ForeignServer* foreign_server) const {
}

void RasterDataWrapper::validateTableOptions(const ForeignTable* foreign_table) const {
  CHECK(foreign_table);
  AbstractFileStorageDataWrapper::validateTableOptions(foreign_table);
  validate_int_option(*foreign_table, RASTER_WIDTH_KEY);
  validate_int_option(*foreign_table, RASTER_HEIGHT_KEY);
  // Angle needs no validation because it defaults to "false".
}

const std::set<std::string_view>& RasterDataWrapper::getSupportedTableOptions() const {
  return supported_table_options_;
}

void RasterDataWrapper::validateUserMappingOptions(
    const UserMapping* user_mapping,
    const ForeignServer* foreign_server) const {}

const std::set<std::string_view>& RasterDataWrapper::getSupportedUserMappingOptions()
    const {
  return supported_user_mapping_options_;
}

void RasterDataWrapper::importBandChunk(AbstractBuffer* buffer, const ChunkKey& key) {
  const auto& [db_id, tb_id, col_id, frag_id] = split_key(key);
  const auto& chunk_box = chunk_bounding_boxes_.at(frag_id);
  const auto& cd_type = cds_.at(col_id - 1)->columnType;  // -1 to start at base 0.
  const auto& type = cd_type.get_type();
  const auto& num_pixels = chunk_box.num_pixels;
  const auto band_idx = col_id - num_point_columns_ - 1;  // -1 to start at base 0.

  buffer->setSqlType(cd_type);
  buffer->initEncoder(cd_type);

  std::unique_ptr<int8_t[]> byte_buf_ptr(new int8_t[num_pixels * cd_type.get_size()]);
  auto byte_buffer = byte_buf_ptr.get();

  try {
    raster_importer_.getRawPixelsFineGrained(0, band_idx, chunk_box, type, byte_buffer);
  } catch (std::runtime_error& e) {
    LOG(ERROR) << "could not get raw pixels: " << e.what();
    return;
  }

  const auto [null_value, null_value_valid] = raster_importer_.getBandNullValue(band_idx);
  if (null_value_valid) {
    replace_raster_nulls(byte_buffer, num_pixels, null_value, type);
  }

  append_buffer(buffer, chunk_metadata_map_[key], byte_buffer, num_pixels, cd_type);
}

void RasterDataWrapper::importPointChunk(AbstractBuffer* buffer, const ChunkKey& key) {
  CHECK(!is_varlen_index_key(key))
      << "Unexpected type for point data: " << show_chunk(key);

  const auto& [db_id, tb_id, col_id, frag_id] = split_key(key);
  const auto& chunk_box = chunk_bounding_boxes_.at(frag_id);
  const auto& cd_type = cds_.at(col_id - 1)->columnType;  // -1 to start at base 0.
  const auto& num_pixels = chunk_box.num_pixels;

  buffer->setSqlType(cd_type);
  buffer->initEncoder(cd_type);

  // Point metadata will already have been as updated as is useful, so don't bother
  // updating the metadata from what already exists when we read more data here.
  auto& [lons, lats, angles] = getCoords(chunk_box, frag_id);
  if (cd_type.get_type() == kFLOAT) {
    CHECK(isAngleColumn(col_id))
        << "Angle column in unexpected place: col_id = " << col_id;
    append_buffer(buffer,
                  chunk_metadata_map_[key],
                  reinterpret_cast<int8_t*>(angles.get()),
                  num_pixels,
                  cd_type);
  } else if (cd_type.get_type() == kARRAY) {
    CHECK_EQ(col_id, 2) << "Array physical column in unexpected place";
    for (int i = 0; i < num_pixels; ++i) {
      auto compressed_coords =
          Geospatial::compress_coords({lons[i], lats[i]}, cds_.at(0)->columnType);
      append_buffer_skip_metadata_update(buffer, compressed_coords);
    }
  } else if (cd_type.get_type() == kDOUBLE) {
    CHECK_LE(col_id, 2) << "lat/lon columns in unexpected place";
    bool is_lon = (col_id == 1);
    auto& point_vec = (is_lon) ? lons : lats;
    // Lat/Lon metadata is pre-calculated and needs no validation, so we can save time by
    // avoiding the encoder here and not updating metadata.
    append_buffer_skip_metadata_update(buffer, point_vec.get(), num_pixels);
  } else if (cd_type.get_type() == kPOINT) {
    // Point data is only represented in the logical column and should not be populated.
  } else {
    UNREACHABLE() << "Unexpected type: " << cd_type.get_type()
                  << " at column: " << col_id;
  }
}

std::string RasterDataWrapper::getFilePath() const {
  CHECK(foreign_table_);
  return foreign_table_->getOption(FILE_PATH_KEY).value();
}

int32_t RasterDataWrapper::getChunkWidth() const {
  CHECK(foreign_table_);
  return std::stoi(foreign_table_->getOption(RASTER_WIDTH_KEY).value());
}

int32_t RasterDataWrapper::getChunkHeight() const {
  CHECK(foreign_table_);
  return std::stoi(foreign_table_->getOption(RASTER_HEIGHT_KEY).value());
}

import_export::RasterImporter::PointType RasterDataWrapper::getPointType() const {
  CHECK_GT(cds_.size(), 0U) << "Can't get point type if columns haven't been populated.";
  return import_export::RasterImporter::createPointType(
      toString(cds_.at(0)->columnType.get_type()));
}

bool RasterDataWrapper::hasComputeAngle() const {
  CHECK(foreign_table_);
  return foreign_table_->getOptionAsBool(RASTER_POINT_ANGLE_KEY);
}

RasterDataWrapper::RasterShape RasterDataWrapper::getRasterShape() const {
  const auto raster_width = raster_importer_.getBandsWidth();
  const auto raster_height = raster_importer_.getBandsHeight();
  return {raster_width, raster_height};
}

bool RasterDataWrapper::isPointColumn(int32_t column_idx) const {
  CHECK_GE(num_point_columns_, 0);
  return (column_idx <= num_point_columns_);
}

bool RasterDataWrapper::isAngleColumn(int32_t column_idx) const {
  CHECK_GE(num_point_columns_, 0);
  return (hasComputeAngle() && (column_idx == num_point_columns_));
}

void RasterDataWrapper::cacheMetadata(const ChunkKey& key,
                                      const std::shared_ptr<ChunkMetadata>& meta) {
  LOG_IF(INFO, g_raster_logging)
      << "Encoded metadata: " << show_chunk(key) << ": " << *meta;
  chunk_metadata_map_[key] = meta;
}

CoordBuffers& RasterDataWrapper::getCoords(const ChunkBoundingBox& chunk_box,
                                           const int32_t frag_id) {
  const auto [x_start, y_start, width, height, num_pixels] = chunk_box;
  // Cache point data as x and y are created simultaneously.
  auto cached_point = UnprojectedPoint(x_start, y_start);
  if (cached_coords_.count(cached_point) < 1) {
    if (hasComputeAngle()) {
      // Calculating the compute angle is dependent on all x values before it (back to
      // 0), so if we are calculating a compute angle we need to also do all x values
      // before it in the same scanline and put them in the cache.  Otherwise we can just
      // calculate the chunk exclusively.
      if (x_start != 0) {
        // The last chunk horizontally can have a different size than those before it, so
        // check to make sure we have the same width as the chunk before.  All but the the
        // last fragment in a row are guaranteed to have the same width, so we only need
        // to check that we aren't the last.
        const auto uniform_width = chunk_bounding_boxes_.at(frag_id - 1).width;
        auto cur_point = UnprojectedPoint(0, y_start);
        ChunkBoundingBox cur_chunk_box(0, y_start, uniform_width, height);
        if (cached_coords_.count(cur_point) < 1) {
          cached_coords_.emplace(std::make_pair(
              cur_point,
              raster_importer_.getProjectedPixelCoordChunks(cur_chunk_box, true)));
        }
        // Iterate through rest of the chunks in this scanline up to the current one.
        for (int x = uniform_width; x < x_start; x += uniform_width) {
          auto& [prev_lons, prev_lats, _] = cached_coords_.at(cur_point);
          cur_point = UnprojectedPoint(x, y_start);
          ChunkBoundingBox prev_chunk_box = cur_chunk_box;
          cur_chunk_box = ChunkBoundingBox(x, y_start, uniform_width, height);
          if (cached_coords_.count(cur_point) < 1) {
            cached_coords_.emplace(std::make_pair(
                cur_point,
                raster_importer_.getProjectedPixelCoordChunks(cur_chunk_box,
                                                              true,
                                                              prev_lons.get(),
                                                              prev_lats.get(),
                                                              &prev_chunk_box)));
          }
        }
        // Finally cache the actual chunk we are fetching (which may have a unique width).
        auto& [prev_lons, prev_lats, _] = cached_coords_.at(cur_point);
        cached_coords_.emplace(std::make_pair(
            cached_point,
            raster_importer_.getProjectedPixelCoordChunks(
                chunk_box, true, prev_lons.get(), prev_lats.get(), &cur_chunk_box)));
        return cached_coords_.at(cached_point);
      }
    }
    cached_coords_.emplace(std::make_pair(
        cached_point,
        raster_importer_.getProjectedPixelCoordChunks(chunk_box, hasComputeAngle())));
  }
  return cached_coords_.at(cached_point);
}

}  // namespace foreign_storage
