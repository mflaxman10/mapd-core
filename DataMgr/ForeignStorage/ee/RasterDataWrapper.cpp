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
#include "ImportExport/Importer.h"  // Needed for gdalGetAllFilesInArchive().
#include "ImportExport/RasterImporter.h"
#include "Shared/JsonUtils.h"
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
    return;  // No value is allowed because we will default to auto;
  }
  auto value = option.value();
  try {
    if (std::stoi(value) < 1) {
      throw InvalidIntOptionException(table_name, option_key, value);
    }
  } catch (const std::invalid_argument& e) {
    throw InvalidIntOptionException(table_name, option_key, value);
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

void validate_raster_point_transform_option(const std::list<ColumnDescriptor>& columns,
                                            const ForeignTable& foreign_table) {
  auto option = foreign_table.getOption(RasterDataWrapper::RASTER_POINT_TRANSFORM_KEY);
  auto pt_string = option.has_value() ? to_upper(option.value()) : "";
  if (!pt_string.empty() && pt_string != "NONE" && pt_string != "AUTO" &&
      pt_string != "FILE" && pt_string != "WORLD") {
    throw InvalidOptionException("Invalid value (" + pt_string + ") for: " +
                                 RasterDataWrapper::RASTER_POINT_TRANSFORM_KEY);
  }
  auto it = columns.begin();
  const auto& first_col_type = it->columnType.get_type();
  if (pt_string == "NONE") {
    if (first_col_type != kINT && first_col_type != kSMALLINT) {
      throw ColumnTypeMismatchException(
          RasterDataWrapper::RASTER_POINT_TRANSFORM_KEY +
          " = 'NONE' requires point columns of INT or SMALLINT type.");
    }
  } else if (pt_string == "WORLD") {
    if (first_col_type == kINT || first_col_type == kSMALLINT) {
      throw ColumnTypeMismatchException(
          RasterDataWrapper::RASTER_POINT_TRANSFORM_KEY +
          " = 'WORLD' requires point columns of DOUBLE or POINT type.");
    }
  }
  // 'AUTO' type is left to the raster importer to validate, as we need to read from file.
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

void update_encoder_metadata(Encoder* encoder, const ChunkMetadata& meta) {
  const auto& stats = meta.chunkStats;
  const auto& has_nulls = stats.has_nulls;
  encoder->setNumElems(meta.numElements);
  if (meta.sqlType.is_fp()) {
    encoder->updateStats(extract_min_stat_fp_type(stats, meta.sqlType), has_nulls);
    encoder->updateStats(extract_max_stat_fp_type(stats, meta.sqlType), has_nulls);
  } else if (meta.sqlType.is_extractable_int_type()) {
    encoder->updateStats(extract_min_stat_int_type(stats, meta.sqlType), has_nulls);
    encoder->updateStats(extract_max_stat_int_type(stats, meta.sqlType), has_nulls);
  }
}

// For some updates we only want to write data to the buffer without updating the metadata
// or performing validation, so we skip the encoder and write directly to the buffer.
template <typename T>
void append_buffer_skip_metadata_update(AbstractBuffer* buffer,
                                        T* input,
                                        size_t num_elems,
                                        const ChunkMetadata& meta) {
  // 'input' *should* be a const reference.  Update this when we fix the
  // AbstractBuffer::append() interface.
  buffer->append(reinterpret_cast<int8_t*>(input), num_elems * sizeof(T));

  // We can skip the traditional encoder append because we already know what the metadata
  // is, but we still need to insert this metadata into the encoder or the fragmenter may
  // get confused.
  update_encoder_metadata(buffer->getEncoder(), meta);
}

template <typename T>
void append_buffer_skip_metadata_update(AbstractBuffer* buffer,
                                        std::vector<T>& input,
                                        const ChunkMetadata& meta) {
  append_buffer_skip_metadata_update(buffer, input.data(), input.size(), meta);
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

template <typename T>
std::shared_ptr<ChunkMetadata> create_metadata_from_double(
    const SQLTypeInfo& type,
    const size_t num_elems,
    const std::pair<double, double> min_max,
    const bool has_nulls = false) {
  const auto& [min, max] = min_max;
  const auto new_min = static_cast<T>(min);
  const auto new_max = static_cast<T>(max);
  return std::make_shared<ChunkMetadata>(
      type,
      num_elems * type.get_size(),
      num_elems,
      ChunkStats{make_datum<T>(new_min), make_datum<T>(new_max), has_nulls});
}

void validate_point_column_types(const std::list<ColumnDescriptor>& columns,
                                 const ForeignTable& foreign_table) {
  // First two physical columns MUST represent a point.  This can either by a logical
  // POINT column, or two lat/lon columns of appropriate types.
  if (columns.size() < 1) {
    throw ColumnTypeMismatchException(
        "A raster table must contain at least one column for point representation: "
        "(Table '" +
        foreign_table.tableName + "' only has " + to_string(columns.size()) +
        " columns.");
  }

  auto it = columns.begin();
  const auto& first_col_type = it->columnType.get_type();
  if (columns.size() < 2) {
    if (!is_point_type(first_col_type)) {
      throw ColumnTypeMismatchException(
          "The first column(s) of a Raster Table must be of type POINT, or lon/lat "
          "(matching columns of type INT/SMALLINT/FLOAT/DOUBLE).  (Table '" +
          foreign_table.tableName + "' only has one column of type '" +
          toString(first_col_type) + "'");
    }
  }

  const auto& second_col_type = (++it)->columnType.get_type();
  if (!is_point_type(first_col_type) &&
      !is_lat_lon_type_pair_compatible(first_col_type, second_col_type)) {
    throw ColumnTypeMismatchException(
        "The first column of a Raster Table must be of type POINT, or lon/lat "
        "(matching columns of type INT/SMALLINT/FLOAT/DOUBLE).  (Table '" +
        foreign_table.tableName + "' with columns: '" + toString(first_col_type) +
        "', '" + toString(second_col_type) + "'");
  }
}

void validate_compute_angle_column_type(const std::list<ColumnDescriptor>& columns,
                                        const ForeignTable& foreign_table) {
  // If the table has a compute angle, then it MUST be represented by the third physical
  // column as a float (which may be the second logical column if the first is a POINT).
  if (foreign_table.getOptionAsBool(RasterDataWrapper::RASTER_POINT_ANGLE_KEY)) {
    auto it = columns.begin();
    const auto& first_col_type = it->columnType.get_type();
    size_t angle_col_idx = is_point_type(first_col_type) ? 2 : 3;
    // The compute_angle option was specified, so we should expect the third physical
    // column to be an angle column.
    if (columns.size() < angle_col_idx) {
      throw ColumnTypeMismatchException("Raster Table '" + foreign_table.tableName +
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
          "Raster Table '" + foreign_table.tableName + " with '" +
          RasterDataWrapper::RASTER_POINT_ANGLE_KEY +
          "'  expects a compute angle column of "
          "type FLOAT after the lon/lat column(s).  Column type is '" +
          toString(angle_type) + "'.");
    }
  }
}

void validate_band_filtering(const std::list<ColumnDescriptor>& columns,
                             const ForeignTable& foreign_table) {
  auto filter_option =
      foreign_table.getOption(RasterDataWrapper::RASTER_FILTER_BANDS_KEY);
  if (!filter_option.has_value() || filter_option->empty()) {
    // No option to validate.  This means use all bands and we won't know if there is a
    // schema mismatch until we we read from the raster file.
    return;
  }

  int32_t num_point_columns = 1;
  if (!is_point_type(columns.begin()->columnType.get_type())) {
    // We have two logical columns representing points.
    num_point_columns++;
  }
  if (foreign_table.getOptionAsBool(RasterDataWrapper::RASTER_POINT_ANGLE_KEY)) {
    // We have a column representing compute angle.
    num_point_columns++;
  }
  // We now know which column is the first band column.
  std::vector<std::string> band_name_mappings;
  boost::split(band_name_mappings, filter_option.value(), boost::is_any_of(","));
  if (columns.size() != band_name_mappings.size() + num_point_columns) {
    throw ColumnTypeMismatchException(
        "The number of bands chosen (" + std::to_string(band_name_mappings.size()) +
        ") does not match the table schema (" + std::to_string(num_point_columns) +
        " point columns + " + std::to_string(columns.size() - num_point_columns) + ").");
  }

  for (const auto& band_name_pair : band_name_mappings) {
    std::vector<std::string> tokens;
    boost::split(tokens, band_name_pair, boost::is_any_of("="));
    if (tokens.size() < 1 || tokens.size() > 2) {
      throw ColumnTypeMismatchException("Bad band name mapping for: " + band_name_pair);
    }
  }
}

template <typename T>
std::unique_ptr<T[]> cast_double_array(double* in_array, int32_t num_elems) {
  auto out_array = std::unique_ptr<T[]>(new T[num_elems]);
  for (auto i = 0; i < num_elems; ++i) {
    out_array[i] = static_cast<T>(in_array[i]);
  }
  return out_array;
}

std::vector<ChunkBoundingBox> map_raster_shape_to_bounding_boxes(
    const RasterDataWrapper::RasterShape& raster_shape,
    const RasterDataWrapper::ChunkShape& chunk_shape,
    const int32_t num_fragments) {
  std::vector<ChunkBoundingBox> chunk_boxes;
  chunk_boxes.reserve(num_fragments);
  const auto& [raster_width, raster_height] = raster_shape;
  const auto& [chunk_width, chunk_height] = chunk_shape;
  // The last fragment in each row/column may be smaller than the others if the raster
  // size and the chunk size are not exact multiples, so we need to re-calculate the
  // width/height for these custom fragment sizes.
  const int32_t width_in_frags = div_round_up(raster_width, chunk_width);
  for (int32_t frag = 0; frag < num_fragments; ++frag) {
    const int32_t x = (frag % width_in_frags) * chunk_width,
                  y = (frag / width_in_frags) * chunk_height,
                  width = std::min(raster_width - x, chunk_width),
                  height = std::min(raster_height - y, chunk_height);
    chunk_boxes.emplace_back(ChunkBoundingBox(x, y, width, height));
  }
  return chunk_boxes;
}

RasterDataWrapper::RasterShape get_raster_shape(
    import_export::RasterImporter& raster_importer) {
  const auto raster_width = raster_importer.getBandsWidth();
  const auto raster_height = raster_importer.getBandsHeight();
  return {raster_width, raster_height};
}

std::string get_as_string(const OptionsMap& map, const std::string& key) {
  auto it = map.find(key);
  return (it == map.end()) ? "" : it->second;
}

std::vector<int32_t> get_file_fragment_borders_from_json(rapidjson::Document& doc) {
  const auto& file_frag_obj = json_utils::get_member(doc, "file_fragment_borders");
  return json_utils::get_int_vector(file_frag_obj);
}

std::vector<ChunkBoundingBox> get_chunk_bounding_boxes_from_json(
    rapidjson::Document& doc) {
  const auto& chunk_boxes_obj = json_utils::get_member(doc, "chunk_bounding_boxes");
  CHECK(chunk_boxes_obj.IsArray())
      << "value '" << chunk_boxes_obj.GetString() << "' is not an array.";

  std::vector<ChunkBoundingBox> chunk_boxes;
  for (rapidjson::SizeType i = 0; i < chunk_boxes_obj.Size(); ++i) {
    const auto& chunk_obj = chunk_boxes_obj[i];
    chunk_boxes.emplace_back(json_utils::get_int_member(chunk_obj, "x"),
                             json_utils::get_int_member(chunk_obj, "y"),
                             json_utils::get_int_member(chunk_obj, "width"),
                             json_utils::get_int_member(chunk_obj, "height"));
  }
  return chunk_boxes;
}
}  // namespace

const std::set<std::string_view> RasterDataWrapper::supported_table_options_{
    RASTER_WIDTH_KEY,
    RASTER_HEIGHT_KEY,
    RASTER_POINT_ANGLE_KEY,
    RASTER_FILTER_BANDS_KEY,
    RASTER_POINT_TRANSFORM_KEY};

RasterDataWrapper::RasterDataWrapper()
    : db_id_{-1}, foreign_table_{nullptr}, user_mapping_{nullptr} {}

RasterDataWrapper::RasterDataWrapper(const int db_id,
                                     const ForeignTable* foreign_table,
                                     const UserMapping* user_mapping)
    : db_id_{db_id}, foreign_table_{foreign_table}, user_mapping_{user_mapping} {}

void RasterDataWrapper::initializeRasterImporter(
    import_export::RasterImporter& raster_importer,
    const std::string& file) {
  auto& server = foreign_table_->foreign_server;
  try {
    gdal::init();
    if (user_mapping_) {
      CHECK(server);
      using ADW = AbstractFileStorageDataWrapper;
      const auto& options = user_mapping_->getUnencryptedOptions();
      const auto aws_region = server->getOptionAsString(ADW::AWS_REGION_KEY);
      const auto s3_endpoint = server->getOptionAsString(ADW::S3_ENDPOINT);
      const auto s3_access_key = get_as_string(options, ADW::S3_ACCESS_KEY);
      const auto s3_secret_key = get_as_string(options, ADW::S3_SECRET_KEY);
      const auto s3_session_token = get_as_string(options, ADW::S3_SESSION_TOKEN);
      gdal::setAuthorizationTokens(
          aws_region, s3_endpoint, s3_access_key, s3_secret_key, s3_session_token);
    }

    raster_importer.detect(file,
                           getRasterFilterBands(),  // specified band names
                           "",                      // specified band dimensions
                           getPointType(),
                           getRasterPointTransform(),
                           hasComputeAngle(),
                           true,  // throw on error
                           {}     // metadata column info
    );

    // TODO(Misiu): Single thread for now.
    // This doesn't import band data, it's loading things like transformation functions
    // which we will need to generate point data.
    size_t max_threads{1};
    raster_importer.import(max_threads, true);
  } catch (const std::runtime_error& e) {
    throw ForeignStorageException(e.what());
  }

  if (g_raster_logging) {
    const auto point_names_and_sql_types = raster_importer.getPointNamesAndSQLTypes();
    const auto band_names_and_types = raster_importer.getBandNamesAndSQLTypes();
    std::stringstream ss;
    ss << "col names and sql types in raster file: {";
    for (const auto& names_and_sql_types :
         {point_names_and_sql_types, band_names_and_types}) {
      for (const auto& [col_name, sql_type] : names_and_sql_types) {
        ss << col_name << ": " << sql_type << ", ";
      }
    }
    LOG_IF(INFO, g_raster_logging) << ss.str() << "}";
  }
}

std::pair<ProjectedPoint, ProjectedPoint> RasterDataWrapper::getPointChunkMinMax(
    const ChunkBoundingBox& chunk_box,
    import_export::RasterImporter& raster_importer) const {
  ProjectedLon lon_min = std::numeric_limits<double_t>::max(),
               lon_max = std::numeric_limits<double_t>::lowest();
  ProjectedLat lat_min = std::numeric_limits<double_t>::max(),
               lat_max = std::numeric_limits<double_t>::lowest();
  const auto boarder_points = get_boarder_points(chunk_box);
  for (const auto& [x, y] : boarder_points) {
    const auto& [dx, dy] = raster_importer.getProjectedPixelCoord(0, x, y);
    lon_min = std::min(dx, lon_min);
    lon_max = std::max(dx, lon_max);
    lat_min = std::min(dy, lat_min);
    lat_max = std::max(dy, lat_max);
  }
  return {{lon_min, lon_max}, {lat_min, lat_max}};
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
  auto& raster_importer = getRasterImporter(frag_id);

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
  } else {
    CHECK_EQ(first_type.get_type(), second_type.get_type());
    const auto [lon_min_max, lat_min_max] =
        getPointChunkMinMax(chunk_box, raster_importer);
    if (first_type.get_type() == kDOUBLE) {
      return std::make_pair(
          create_metadata_from_double<double_t>(first_type, num_pixels, lon_min_max),
          create_metadata_from_double<double_t>(first_type, num_pixels, lat_min_max));
    } else if (first_type.get_type() == kINT) {
      return std::make_pair(
          create_metadata_from_double<int32_t>(first_type, num_pixels, lon_min_max),
          create_metadata_from_double<int32_t>(first_type, num_pixels, lat_min_max));
    } else if (first_type.get_type() == kSMALLINT) {
      return std::make_pair(
          create_metadata_from_double<int16_t>(first_type, num_pixels, lon_min_max),
          create_metadata_from_double<int16_t>(first_type, num_pixels, lat_min_max));
    } else {
      UNREACHABLE() << "Unkown point type";
    }
  }
  return {};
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

std::vector<std::string> RasterDataWrapper::getFilesFromPath() const {
  auto timer = DEBUG_TIMER(__func__);
  std::vector<std::string> found_file_paths;
  const auto file_path = getFullFilePath(foreign_table_);
  const auto file_path_options = getFilePathOptions(foreign_table_);
  return shared::local_glob_filter_sort_files(file_path, file_path_options);
}

std::vector<std::string> RasterDataWrapper::getS3FilteredFiles() const {
  CHECK(foreign_table_);
  auto server = foreign_table_->foreign_server;
  CHECK(server);
  CHECK_EQ(server->getOptionAsString(STORAGE_TYPE_KEY), S3_STORAGE_TYPE);

  std::vector<std::string> file_paths;
  auto file_path = "/vsis3/" + getFullFilePath(foreign_table_);
  using ADW = AbstractFileStorageDataWrapper;
  import_export::CopyParams copy_params;
  if (user_mapping_) {
    const auto& options = user_mapping_->getUnencryptedOptions();
    copy_params.s3_region = server->getOptionAsString(ADW::AWS_REGION_KEY);
    copy_params.s3_endpoint = server->getOptionAsString(ADW::S3_ENDPOINT);
    copy_params.s3_access_key = get_as_string(options, ADW::S3_ACCESS_KEY);
    copy_params.s3_secret_key = get_as_string(options, ADW::S3_SECRET_KEY);
    copy_params.s3_session_token = get_as_string(options, ADW::S3_SESSION_TOKEN);
  }
  if (!Geospatial::GDAL::supportsNetworkFileAccess()) {
    throw ForeignStorageException{
        "S3 geo file import not supported! Update to GDAL 2.2 or later!"};
  }
  auto s3_files =
      import_export::Importer::gdalGetAllFilesInArchive(file_path, copy_params);
  if (s3_files.empty()) {
    // File was not a directory, so assume single file.
    file_paths.emplace_back(file_path);
  } else {
    auto filtered_files =
        shared::glob_filter_sort_files(s3_files, getFilePathOptions(foreign_table_));
    for (const auto& file : filtered_files) {
      file_paths.emplace_back(file_path + "/" + file);
    }
  }
  return file_paths;
}

void RasterDataWrapper::populateChunkMetadata(
    ChunkMetadataVector& chunk_metadata_vector) {
  clearWrapperData();

  // Needs a list of columns and will identify which of them are point vs band columns.
  initializeColumns();

  std::vector<std::string> file_paths =
      (foreign_table_->foreign_server->getOptionAsString(STORAGE_TYPE_KEY) ==
       S3_STORAGE_TYPE)
          ? getS3FilteredFiles()
          : getFilesFromPath();

  auto num_fragments = mapFilesToWrapper(file_paths);
  initializeMetadataMap(num_fragments);

  // Copy the output.
  for (const auto& [key, metadata] : chunk_metadata_map_) {
    chunk_metadata_vector.emplace_back(std::make_pair(key, metadata));
  }
}

import_export::RasterImporter& RasterDataWrapper::getRasterImporter(
    int32_t frag_id) const {
  CHECK_EQ(file_fragment_borders_.size(), importers_.size())
      << "mismatch between number of files and number of importers.";
  for (auto i = 0U; i < file_fragment_borders_.size(); ++i) {
    if (frag_id < file_fragment_borders_.at(i)) {
      return *(importers_.at(i));
    }
  }
  return *(importers_.at(importers_.size() - 1));
}

std::map<UnprojectedPoint, import_export::RasterImporter::CoordBuffers>&
RasterDataWrapper::getCoordinateCache(int32_t frag_id) {
  CHECK_EQ(file_fragment_borders_.size(), coordinate_caches_.size())
      << "mismatch between number of files and number of coordinate caches.";
  for (auto i = 0U; i < file_fragment_borders_.size(); ++i) {
    if (frag_id < file_fragment_borders_.at(i)) {
      return coordinate_caches_.at(i);
    }
  }
  return coordinate_caches_.at(coordinate_caches_.size() - 1);
}

void RasterDataWrapper::populateChunkBuffers(const ChunkToBufferMap& required_buffers,
                                             const ChunkToBufferMap& optional_buffers,
                                             AbstractBuffer* delete_buffer) {
  for (const auto& [key, buffer] : required_buffers) {
    if (is_varlen_index_key(key)) {
      // The only index buffers currently supported are for POINT type in the point
      // columns, and they will be handled when we run in to the data key.
      continue;
    }

    const auto& [db_id, tb_id, col_id, frag_id] = split_key(key);

    if (isPointColumn(col_id)) {
      AbstractBuffer* idx_buffer = nullptr;
      if (is_varlen_data_key(key)) {
        ChunkKey idx_key = key;
        idx_key[CHUNK_KEY_VARLEN_IDX] = 2;
        CHECK_EQ(cds_.at(key[CHUNK_KEY_COLUMN_IDX] - 1)->columnType.get_type(), kPOINT)
            << "Only POINT type varlen keys are currently supported in Raster "
               "HeavyConnect";
        CHECK(required_buffers.find(idx_key) != required_buffers.end())
            << "Data varlen key requested with no index key";
        idx_buffer = required_buffers.at(idx_key);
      }
      importPointChunk(buffer, key, idx_buffer);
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
  std::stringstream ss;
  ss << "{";
  ss << "\"file_fragment_borders\": [";
  std::string delim = "";
  for (const auto& border : file_fragment_borders_) {
    ss << delim << border;
    delim = ", ";
  }
  ss << "], ";

  ss << "\"chunk_bounding_boxes\": [";
  delim = "";
  for (const auto& chunk_box : chunk_bounding_boxes_) {
    ss << delim << "{"
       << "\"x\": " << chunk_box.x_offset << ", \"y\": " << chunk_box.y_offset
       << ", \"width\": " << chunk_box.width << ", \"height\": " << chunk_box.height
       << "}";
    delim = ", ";
  }
  ss << "]";
  ss << "}";
  return ss.str();
}

import_export::RasterImporter* RasterDataWrapper::createNewImporter() {
  // We need a coordinate cache for every importer.
  coordinate_caches_.emplace_back(
      std::map<UnprojectedPoint, import_export::RasterImporter::CoordBuffers>{});
  auto raster_importer_ptr =
      importers_.emplace_back(std::make_unique<import_export::RasterImporter>()).get();
  CHECK_EQ(importers_.size(), coordinate_caches_.size());
  return raster_importer_ptr;
}

void RasterDataWrapper::restoreDataWrapperInternals(
    const std::string& wrapper_file_path,
    const ChunkMetadataVector& chunk_metadata) {
  clearWrapperData();
  // TODO(Misiu): Validate schema before initializing columns.
  initializeColumns();

  // Read recoverable fields from the serialized json file.
  auto doc = json_utils::read_from_file(wrapper_file_path);
  if (!doc.IsObject()) {
    throw json_utils::json_schema_error("Document is not an object.");
  }
  file_fragment_borders_ = get_file_fragment_borders_from_json(doc);
  chunk_bounding_boxes_ = get_chunk_bounding_boxes_from_json(doc);

  // Create new importers for each file.
  std::vector<std::string> file_paths =
      (foreign_table_->foreign_server->getOptionAsString(STORAGE_TYPE_KEY) ==
       S3_STORAGE_TYPE)
          ? getS3FilteredFiles()
          : getFilesFromPath();

  for (auto file : file_paths) {
    auto raster_importer = createNewImporter();
    initializeRasterImporter(*raster_importer, file);
  }

  // Restore metadata.
  for (const auto& [key, meta] : chunk_metadata) {
    chunk_metadata_map_[key] = meta;
  }

  // Check that the objects we recovered match what we expect in the metadata.
  if (importers_.size() != file_fragment_borders_.size()) {
    throw std::runtime_error{"Unexpected number of files mapped in restored wrapper."};
  }
  if (coordinate_caches_.size() != file_fragment_borders_.size()) {
    throw std::runtime_error{
        "Unexpected number of caches maped to files in restored wrapper."};
  }
  if (chunk_bounding_boxes_.size() * cds_.size() != chunk_metadata.size()) {
    throw std::runtime_error{"Unexpected metadata mapping when restoring wrapper."};
  }

  is_restored_ = true;
}

bool RasterDataWrapper::isRestored() const {
  return is_restored_;
}

void RasterDataWrapper::validateSchema(const std::list<ColumnDescriptor>& columns,
                                       const ForeignTable* foreign_table) const {
  CHECK(foreign_table);
  validate_point_column_types(columns, *foreign_table);
  validate_compute_angle_column_type(columns, *foreign_table);
  validate_band_filtering(columns, *foreign_table);
  validate_raster_point_transform_option(columns, *foreign_table);
}

void RasterDataWrapper::validateTableOptions(const ForeignTable* foreign_table) const {
  CHECK(foreign_table);
  AbstractFileStorageDataWrapper::validateTableOptions(foreign_table);
  validate_int_option(*foreign_table, RASTER_WIDTH_KEY);
  validate_int_option(*foreign_table, RASTER_HEIGHT_KEY);
}

const std::set<std::string_view>& RasterDataWrapper::getSupportedTableOptions() const {
  static const auto supported_table_options = getAllTableOptions();
  return supported_table_options;
}

std::set<std::string_view> RasterDataWrapper::getAllTableOptions() const {
  std::set<std::string_view> supported_table_options(
      AbstractFileStorageDataWrapper::getSupportedTableOptions().begin(),
      AbstractFileStorageDataWrapper::getSupportedTableOptions().end());
  supported_table_options.insert(supported_table_options_.begin(),
                                 supported_table_options_.end());
  return supported_table_options;
}

void RasterDataWrapper::importBandChunk(AbstractBuffer* buffer, const ChunkKey& key) {
  const auto& [db_id, tb_id, col_id, frag_id] = split_key(key);
  const auto& chunk_box = chunk_bounding_boxes_.at(frag_id);
  const auto& cd_type = cds_.at(col_id - 1)->columnType;  // -1 to start at base 0.
  const auto& type = cd_type.get_type();
  const auto& num_pixels = chunk_box.num_pixels;
  const auto band_idx = col_id - num_point_columns_ - 1;  // -1 to start at base 0.
  auto& raster_importer = getRasterImporter(frag_id);

  buffer->setSqlType(cd_type);
  buffer->initEncoder(cd_type);
  // Set the metadata to empty for now so if we fail to read it will be accurate.
  buffer->getEncoder()->getMetadata(chunk_metadata_map_[key]);

  std::unique_ptr<int8_t[]> byte_buf_ptr(new int8_t[num_pixels * cd_type.get_size()]);
  auto byte_buffer = byte_buf_ptr.get();

  try {
    raster_importer.getRawPixelsFineGrained(0, band_idx, chunk_box, type, byte_buffer);
  } catch (std::runtime_error& e) {
    LOG(ERROR) << "could not get raw pixels: " << e.what();
    return;
  }

  const auto [null_value, null_value_valid] = raster_importer.getBandNullValue(band_idx);
  if (null_value_valid) {
    replace_raster_nulls(byte_buffer, num_pixels, null_value, type);
  }

  append_buffer(buffer, chunk_metadata_map_[key], byte_buffer, num_pixels, cd_type);
}

void RasterDataWrapper::importPointChunk(AbstractBuffer* buffer,
                                         const ChunkKey& key,
                                         AbstractBuffer* idx_buffer) {
  CHECK(!is_varlen_index_key(key))
      << "Unexpected type for point data: " << show_chunk(key);

  const auto& [db_id, tb_id, col_id, frag_id] = split_key(key);
  const auto& chunk_box = chunk_bounding_boxes_.at(frag_id);
  const auto& cd_type = cds_.at(col_id - 1)->columnType;  // -1 to start at base 0.
  const auto& num_pixels = chunk_box.num_pixels;

  buffer->setSqlType(cd_type);
  buffer->initEncoder(cd_type);
  auto& meta = *chunk_metadata_map_[key];

  // Point metadata will already have been as updated as is useful, so don't bother
  // updating the metadata from what already exists when we read more data here.
  auto& [lons, lats, angles] = getCoords(chunk_box, frag_id);
  if (cd_type.get_type() == kFLOAT && isAngleColumn(col_id)) {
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
      append_buffer_skip_metadata_update(buffer, compressed_coords, meta);
    }
  } else if (cd_type.get_type() == kDOUBLE) {
    CHECK_LE(col_id, 2) << "lat/lon columns in unexpected place";
    bool is_lon = (col_id == 1);
    auto& coord_ptr = (is_lon) ? lons : lats;
    // Lat/Lon metadata is pre-calculated and needs no validation, so we can save time by
    // avoiding the encoder here and not updating metadata.
    append_buffer_skip_metadata_update(buffer, coord_ptr.get(), num_pixels, meta);
  } else if (cd_type.get_type() == kINT || cd_type.get_type() == kSMALLINT ||
             cd_type.get_type() == kFLOAT || cd_type.get_type() == kDOUBLE) {
    CHECK_LE(col_id, 2) << "lat/lon columns in unexpected place";
    bool is_lon = (col_id == 1);
    auto& coords = (is_lon) ? lons : lats;
    // TODO(Misiu): Right now we have to cast the double values to other types, we may be
    // able to avoid this by customizing the types stored in cached_coords_ and templating
    // RasterImporter functions.
    if (cd_type.get_type() == kINT) {
      auto int_coord_ptr = cast_double_array<int32_t>(coords.get(), num_pixels);
      append_buffer_skip_metadata_update(buffer, int_coord_ptr.get(), num_pixels, meta);
    } else if (cd_type.get_type() == kSMALLINT) {
      auto short_coord_ptr = cast_double_array<int16_t>(coords.get(), num_pixels);
      append_buffer_skip_metadata_update(buffer, short_coord_ptr.get(), num_pixels, meta);
    } else if (cd_type.get_type() == kFLOAT) {
      auto float_coord_ptr = cast_double_array<float_t>(coords.get(), num_pixels);
      append_buffer_skip_metadata_update(buffer, float_coord_ptr.get(), num_pixels, meta);
    } else if (cd_type.get_type() == kDOUBLE) {
      append_buffer_skip_metadata_update(buffer, coords.get(), num_pixels, meta);
    } else {
      UNREACHABLE();
    }
  } else if (cd_type.get_type() == kPOINT) {
    auto null_vec = std::vector<std::string>(1);  // Null values will be replicated.
    auto str_encoder = dynamic_cast<StringNoneEncoder*>(buffer->getEncoder());
    str_encoder->setIndexBuffer(idx_buffer);
    str_encoder->appendData(&null_vec, 0, num_pixels, true);
    str_encoder->getMetadata(chunk_metadata_map_[key]);
  } else {
    UNREACHABLE() << "Unexpected type: " << cd_type.get_type()
                  << " at column: " << col_id;
  }
}

int32_t RasterDataWrapper::getChunkWidth(
    const import_export::RasterImporter& raster_importer) const {
  CHECK(foreign_table_);
  auto option = foreign_table_->getOption(RASTER_WIDTH_KEY);
  if (!option.has_value()) {
    return raster_importer.getBlockWidth();
  }
  return std::stoi(foreign_table_->getOption(RASTER_WIDTH_KEY).value());
}

int32_t RasterDataWrapper::getChunkHeight(
    const import_export::RasterImporter& raster_importer) const {
  CHECK(foreign_table_);
  auto option = foreign_table_->getOption(RASTER_HEIGHT_KEY);
  if (!option.has_value()) {
    return raster_importer.getBlockHeight();
  }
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

std::string RasterDataWrapper::getRasterFilterBands() const {
  auto filter_option = foreign_table_->getOption(RASTER_FILTER_BANDS_KEY);
  return filter_option.has_value() ? filter_option.value() : "";
}

void RasterDataWrapper::clearWrapperData() {
  importers_.clear();
  file_fragment_borders_.clear();
  cds_.clear();
  chunk_bounding_boxes_.clear();
  coordinate_caches_.clear();
  chunk_metadata_map_.clear();
}

int32_t RasterDataWrapper::mapFilesToWrapper(const std::vector<std::string>& files) {
  int32_t total_num_fragments = 0;
  for (auto file : files) {
    auto raster_importer = createNewImporter();
    initializeRasterImporter(*raster_importer, file);

    const ChunkShape chunk_shape{getChunkWidth(*raster_importer),
                                 getChunkHeight(*raster_importer)};

    const auto raster_shape = get_raster_shape(*raster_importer);

    LOG_IF(INFO, g_raster_logging)
        << "Chunk Shape: {"
        << "width = " << chunk_shape.width << ", height = " << chunk_shape.height
        << ", num_pixels = " << chunk_shape.getNumPixels()
        << ", point_compute_angle = " << hasComputeAngle() << "}";
    LOG_IF(INFO, g_raster_logging)
        << "Raster Shape: {"
        << "width = " << raster_shape.width << ", height = " << raster_shape.height
        << ", num_pixels = " << raster_shape.getNumPixels() << "}";

    auto num_fragments = how_many_chunks_fit_into_raster(raster_shape, chunk_shape);
    total_num_fragments += num_fragments;
    file_fragment_borders_.emplace_back(total_num_fragments);

    auto new_boxes =
        map_raster_shape_to_bounding_boxes(raster_shape, chunk_shape, num_fragments);
    for (const auto& chunk_box : new_boxes) {
      chunk_bounding_boxes_.emplace_back(chunk_box);
    }
  }
  return total_num_fragments;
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
  auto& raster_importer = getRasterImporter(frag_id);
  auto& coordinate_cache = getCoordinateCache(frag_id);
  // Cache point data as x and y are created simultaneously.
  auto cached_point = UnprojectedPoint(x_start, y_start);
  if (coordinate_cache.count(cached_point) < 1) {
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
        if (coordinate_cache.count(cur_point) < 1) {
          coordinate_cache.emplace(std::make_pair(
              cur_point,
              raster_importer.getProjectedPixelCoordChunks(cur_chunk_box, true)));
        }
        // Iterate through rest of the chunks in this scanline up to the current one.
        for (int x = uniform_width; x < x_start; x += uniform_width) {
          auto& [prev_lons, prev_lats, _] = coordinate_cache.at(cur_point);
          cur_point = UnprojectedPoint(x, y_start);
          ChunkBoundingBox prev_chunk_box = cur_chunk_box;
          cur_chunk_box = ChunkBoundingBox(x, y_start, uniform_width, height);
          if (coordinate_cache.count(cur_point) < 1) {
            coordinate_cache.emplace(std::make_pair(
                cur_point,
                raster_importer.getProjectedPixelCoordChunks(cur_chunk_box,
                                                             true,
                                                             prev_lons.get(),
                                                             prev_lats.get(),
                                                             &prev_chunk_box)));
          }
        }
        // Finally cache the actual chunk we are fetching (which may have a unique width).
        auto& [prev_lons, prev_lats, _] = coordinate_cache.at(cur_point);
        coordinate_cache.emplace(std::make_pair(
            cached_point,
            raster_importer.getProjectedPixelCoordChunks(
                chunk_box, true, prev_lons.get(), prev_lats.get(), &cur_chunk_box)));
        return coordinate_cache.at(cached_point);
      }
    }
    coordinate_cache.emplace(std::make_pair(
        cached_point,
        raster_importer.getProjectedPixelCoordChunks(chunk_box, hasComputeAngle())));
  }
  return coordinate_cache.at(cached_point);
}

import_export::RasterImporter::PointTransform RasterDataWrapper::getRasterPointTransform()
    const {
  CHECK(foreign_table_);
  auto option = foreign_table_->getOption(RasterDataWrapper::RASTER_POINT_TRANSFORM_KEY);
  auto pt_string = option.has_value() ? to_upper(option.value()) : "";
  if (pt_string.empty() || pt_string == "AUTO") {
    return import_export::RasterImporter::PointTransform::kAuto;
  } else if (pt_string == "NONE") {
    return import_export::RasterImporter::PointTransform::kNone;
  } else if (pt_string == "FILE") {
    return import_export::RasterImporter::PointTransform::kFile;
  } else if (pt_string == "WORLD") {
    return import_export::RasterImporter::PointTransform::kWorld;
  } else {
    UNREACHABLE();
  }
  return import_export::RasterImporter::PointTransform::kAuto;
}
}  // namespace foreign_storage
