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
#include <boost/algorithm/string.hpp>
#include <boost/filesystem.hpp>
#include <boost/tokenizer.hpp>

#include "Catalog/ForeignTable.h"
#include "DataMgr/StringNoneEncoder.h"
#include "Geospatial/Compression.h"
#include "Geospatial/GDAL.h"
#include "ImportExport/CopyParams.h"
#include "ImportExport/DelimitedParserUtils.h"
#include "ImportExport/RasterImporter.h"
#include "Shared/import_helpers.h"
#include "Shared/misc.h"
#include "Shared/scope.h"

bool g_raster_logging{false};

using gdal = Geospatial::GDAL;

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

TDatum make_point_datum(const std::tuple<double, double, float>& coords,
                        const SQLTypes& cd_type,
                        const SQLTypeInfo& point_type,
                        const bool is_angle,
                        const bool is_lon,
                        const std::pair<int, int> lat_lon) {
  TDatum td;
  td.is_null = false;
  const auto& [dx, dy, angle] = coords;
  const auto& [x, y] = lat_lon;

  if (is_angle) {
    td.val.real_val = static_cast<double>(angle);
    return td;
  }

  switch (cd_type) {
    case kPOINT: {
      td = {};  // Point gets defaulted with an empty value.
    } break;
    case kARRAY: {  // point coords.
      CHECK_EQ(point_type.get_type(), kPOINT);
      // convert lon/lat to bytes (compressed or not) and add to POINT coords buffer
      const auto compressed_coords = Geospatial::compress_coords({dx, dy}, point_type);
      std::vector<TDatum> td_coords_data;
      for (const auto& cc : compressed_coords) {
        TDatum td_byte;
        td_byte.val.int_val = cc;
        td_coords_data.push_back(td_byte);
      }
      td.val.arr_val = td_coords_data;
    } break;
    case kFLOAT:
    case kDOUBLE: {
      td.val.real_val = is_lon ? dx : dy;
    } break;
    case kSMALLINT:
    case kINT: {
      td.val.int_val = static_cast<int64_t>(is_lon ? x : y);
    } break;
    default:
      UNREACHABLE() << "Unknown point type";
  }
  return td;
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

void RasterDataWrapper::initializeChunkSizes(const RasterShape& raster_shape,
                                             const ChunkShape& chunk_shape,
                                             int32_t num_fragments) {
  const auto [raster_width, raster_height] = raster_shape;
  const auto [chunk_width, chunk_height] = chunk_shape;
  chunk_sizes_.clear();
  chunk_sizes_.reserve(num_fragments);
  // The last fragment in each row/column may be smaller than the others if the raster
  // size and the chunk size are not exact multiples, so we need to re-calculate the
  // width/height for these custom fragment sizes.
  const int32_t width_in_frags = div_round_up(raster_width, chunk_width);
  for (int32_t frag = 0; frag < num_fragments; ++frag) {
    const int32_t x = (frag % width_in_frags) * chunk_width,
                  y = (frag / width_in_frags) * chunk_height,
                  width = std::min(raster_width - x, chunk_width),
                  height = std::min(raster_height - y, chunk_height);
    chunk_sizes_.emplace_back(ChunkSize(x, y, width, height));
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

void RasterDataWrapper::initializeMetadataMap(int32_t num_fragments) {
  CHECK(foreign_table_);
  std::vector<std::unique_ptr<ForeignStorageBuffer>> buffers;
  ChunkToBufferMap point_buffers;
  int32_t column_idx = 1;
  // Initialize metadata for all columns.
  for (const auto& cd : cds_) {
    for (int32_t frag_idx = 0; frag_idx < num_fragments; ++frag_idx) {
      const auto num_pixels = chunk_sizes_.at(frag_idx).num_pixels;
      Chunk_NS::Chunk chunk{cd, false};
      const auto& type = cd->columnType;
      ChunkKey data_key, idx_key;
      auto data_buffer = std::make_unique<ForeignStorageBuffer>();
      std::unique_ptr<ForeignStorageBuffer> idx_buffer;
      if (type.is_varlen_indeed()) {
        data_key = {db_id_, foreign_table_->tableId, column_idx, frag_idx, 1};
        idx_key = {db_id_, foreign_table_->tableId, column_idx, frag_idx, 2};
        idx_buffer = std::make_unique<ForeignStorageBuffer>();
        chunk.setIndexBuffer(idx_buffer.get());
        // Only the data key will have metadata.
      } else {
        data_key = {db_id_, foreign_table_->tableId, column_idx, frag_idx};
      }
      chunk.setBuffer(data_buffer.get());
      chunk.initEncoder();
      data_buffer->getEncoder()->setNumElems(num_pixels);
      auto metadata = std::make_shared<ChunkMetadata>();
      data_buffer->getEncoder()->getMetadata(metadata);
      chunk_metadata_map_[data_key] = metadata;
      if (column_idx <= num_point_columns_) {
        // For point columns we want to populate the metadata after, so keep the buffer.
        buffers.emplace_back(std::move(data_buffer));
        point_buffers.insert(std::make_pair(data_key, buffers.back().get()));
        if (type.is_varlen_indeed()) {
          buffers.emplace_back(std::move(idx_buffer));
          point_buffers.insert(std::make_pair(idx_key, buffers.back().get()));
        }
      }
      LOG_IF(INFO, g_raster_logging)
          << "Encoded metadata: " << show_chunk(data_key) << ": " << *metadata;
    }
    column_idx++;
  }

  // Now that all the metadata has been initialized, we can populate the metadata for the
  // point columns by running through the data.
  populateChunkBuffers(point_buffers, {});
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
  initializeChunkSizes(raster_shape, chunk_shape, num_fragments);

  initializeMetadataMap(num_fragments);

  // Copy the output.
  for (const auto& [key, metadata] : chunk_metadata_map_) {
    chunk_metadata_vector.emplace_back(std::make_pair(key, metadata));
  }
}

void RasterDataWrapper::populateChunkBuffers(const ChunkToBufferMap& required_buffers,
                                             const ChunkToBufferMap& optional_buffers,
                                             AbstractBuffer* delete_buffer) {
  // TODO(Misiu): Single thread for now.
  size_t max_threads{1};
  raster_importer_.import(max_threads, true);

  import_export::CopyParams copy_params;
  copy_params.raster_point_type = getRasterPointType();
  // TODO(Misiu): Specify point transform.
  copy_params.raster_point_transform = import_export::RasterPointTransform::kAuto;
  copy_params.raster_point_compute_angle = hasComputeAngle();

  for (const auto& [key, buffer] : required_buffers) {
    // Skip the index key as we will handle both data and index when we hit the data key.
    if (is_varlen_index_key(key)) {
      continue;
    }

    const auto frag_id = key[CHUNK_KEY_FRAGMENT_IDX];
    const auto col_id = key[CHUNK_KEY_COLUMN_IDX] - 1;  // -1 to start at base 0.
    const auto chunk_size = chunk_sizes_.at(frag_id);
    std::vector<std::unique_ptr<import_export::TypedImportBuffer>> import_buffers;
    if (col_id < num_point_columns_) {
      // Import from point columns.
      import_buffers.emplace_back(
          importPointChunk(cds_, chunk_size, copy_params, col_id));
    } else {
      // Import from a band.
      const auto band_id = col_id - num_point_columns_;
      import_buffers.emplace_back(
          importBandChunk(cds_.at(col_id), chunk_size, copy_params, band_id));
    }
    auto data_block_ptrs =
        import_export::TypedImportBuffer::get_data_block_pointers(import_buffers);
    CHECK_EQ(data_block_ptrs.size(), 1U);

    Chunk_NS::Chunk chunk{cds_.at(col_id), false};
    buffer->setSqlType(import_buffers[0]->getTypeInfo());
    chunk.setBuffer(buffer);
    if (is_varlen_data_key(key)) {
      // Find paired index buffer/key.
      ChunkKey index_key = key;
      index_key[CHUNK_KEY_VARLEN_IDX] = 2;
      auto it = required_buffers.find(index_key);
      CHECK(it != required_buffers.end())
          << "Could not find required index key for data key: " << show_chunk(key);
      const auto& index_buffer = it->second;
      chunk.setIndexBuffer(index_buffer);
    }
    chunk.initEncoder();
    chunk.appendData(data_block_ptrs[0], chunk_size.num_pixels, 0);
    auto encoder = buffer->getEncoder();
    encoder->getMetadata(chunk_metadata_map_[key]);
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
  // TODO(Misiu): Give width/height a default 'auto' option.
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

namespace {
template <typename T>
void add_int_values(import_export::TypedImportBuffer* import_buffer,
                    const ColumnDescriptor* cd,
                    const import_export::RasterImporter::RawPixels& raw_pixel_bytes,
                    const import_export::RasterImporter::NullValue& band_null_value,
                    int32_t num_elems) {
  const auto [null_value, null_value_valid] = band_null_value;
  const T* values = reinterpret_cast<const T*>(raw_pixel_bytes.data());
  for (auto idx = 0; idx < num_elems; idx++) {
    const auto& value = values[idx];
    TDatum td;
    if (null_value_valid && value == static_cast<T>(null_value)) {
      td.is_null = true;
      td.val.int_val = inline_int_null_value<T>();
    } else {
      td.is_null = false;
      td.val.int_val = static_cast<int64_t>(value);
    }
    import_buffer->add_value(cd, td, false);
  }
}

template <typename T>
void add_fp_values(import_export::TypedImportBuffer* import_buffer,
                   const ColumnDescriptor* cd,
                   const import_export::RasterImporter::RawPixels& raw_pixel_bytes,
                   const import_export::RasterImporter::NullValue& band_null_value,
                   int32_t num_elems) {
  const auto [null_value, null_value_valid] = band_null_value;
  const T* values = reinterpret_cast<const T*>(raw_pixel_bytes.data());
  for (auto idx = 0; idx < num_elems; idx++) {
    const auto& value = values[idx];
    TDatum td;
    if (null_value_valid && value == static_cast<T>(null_value)) {
      td.is_null = true;
      td.val.real_val = inline_fp_null_value<T>();
    } else {
      td.is_null = false;
      td.val.real_val = static_cast<double>(value);
    }
    import_buffer->add_value(cd, td, false);
  }
}
}  // namespace

std::unique_ptr<import_export::TypedImportBuffer> RasterDataWrapper::importBandChunk(
    const ColumnDescriptor* cd,
    const ChunkSize& chunk_size,
    const import_export::CopyParams& copy_params,
    const int band_idx) {
  CHECK(cd);
  const auto [x_start, y_start, chunk_width, chunk_height, num_pixels] = chunk_size;
  const auto x_end = x_start + chunk_width, y_end = y_start + chunk_height;
  const auto cd_type = cd->columnType.get_type();
  const auto buffer_size = chunk_width * chunk_height * cd->columnType.get_size();

  LOG_IF(INFO, g_raster_logging)
      << "import chunk from (" << x_start << ", " << y_start << ") to (" << x_end << ", "
      << y_end << ") for column '" << cd->columnName << "'.";

  auto import_buf = std::make_unique<import_export::TypedImportBuffer>(cd, nullptr);
  import_buf->clear();
  import_export::RasterImporter::RawPixels raw_pixel_bytes;
  raw_pixel_bytes.resize(buffer_size);

  try {
    raster_importer_.getRawPixelsFineGrained(0,
                                             band_idx,
                                             x_start,
                                             y_start,
                                             chunk_width,
                                             chunk_height,
                                             cd_type,
                                             raw_pixel_bytes);
  } catch (std::runtime_error& e) {
    LOG(ERROR) << "could not get raw pixels: " << e.what();
    import_buf->clear();
    return import_buf;
  }

  const auto null_value = raster_importer_.getBandNullValue(band_idx);
  if (auto buf_ptr = import_buf.get(); cd_type == kSMALLINT) {
    add_int_values<int16_t>(buf_ptr, cd, raw_pixel_bytes, null_value, num_pixels);
  } else if (cd_type == kINT) {
    add_int_values<int32_t>(buf_ptr, cd, raw_pixel_bytes, null_value, num_pixels);
  } else if (cd_type == kBIGINT) {
    add_int_values<int64_t>(buf_ptr, cd, raw_pixel_bytes, null_value, num_pixels);
  } else if (cd_type == kFLOAT) {
    add_fp_values<float>(buf_ptr, cd, raw_pixel_bytes, null_value, num_pixels);
  } else if (cd_type == kDOUBLE) {
    add_fp_values<double>(buf_ptr, cd, raw_pixel_bytes, null_value, num_pixels);
  } else {
    UNREACHABLE();
  }

  return import_buf;
}

std::unique_ptr<import_export::TypedImportBuffer> RasterDataWrapper::importPointChunk(
    const std::vector<const ColumnDescriptor*>& cds,
    const ChunkSize& chunk_size,
    const import_export::CopyParams& copy_params,
    const int32_t point_idx) {
  const auto [x_start, y_start, chunk_width, chunk_height, num_pixels] = chunk_size;
  const auto x_end = x_start + chunk_width, y_end = y_start + chunk_height;
  const auto cd = cds.at(point_idx);
  CHECK(cd);
  const auto cd_type = cd->columnType.get_type();
  const auto is_lon = (point_idx == 0);
  const auto is_angle = (point_idx == 2);
  CHECK(cd_type != kNULLT);

  auto import_buffer = std::make_unique<import_export::TypedImportBuffer>(cd, nullptr);
  import_buffer->clear();

  LOG_IF(INFO, g_raster_logging)
      << "import point chunk from (" << x_start << ", " << y_start << ") to (" << x_end
      << ", " << y_end << ") for column '" << cds.at(point_idx)->columnName << "'.";

  for (int y = y_start; y < y_end; ++y) {
    // TODO(Misiu): This can probably be made data wrapper internal (static).  It will
    // also need to be fine tuned so that we can target a Bounding Box for each fragment
    // rather than every point in the fragment (for efficiency).
    const auto coords = raster_importer_.getProjectedPixelCoords(0, y);
    for (int x = x_start; x < x_end; ++x) {
      auto td = make_point_datum(coords[x],
                                 cd_type,
                                 cds.at(0)->columnType,
                                 (hasComputeAngle() && is_angle),
                                 is_lon,
                                 {x, y});
      import_buffer->add_value(cd, td, false);
    }
  }

  return import_buffer;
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

import_export::RasterPointType RasterDataWrapper::getRasterPointType() const {
  CHECK_GT(cds_.size(), 0U) << "Can't get point type if columns haven't been populated.";
  return import_export::create_raster_point_type(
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

}  // namespace foreign_storage
