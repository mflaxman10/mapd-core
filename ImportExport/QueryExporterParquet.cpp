#include "ImportExport/QueryExporterParquet.h"

#include <arrow/api.h>
#include <arrow/io/api.h>
#include <parquet/arrow/writer.h>
#include <parquet/exception.h>
#include <parquet/properties.h>

#include <boost/variant/get.hpp>

#include <cmath>
#include <cstdio>

#include "Geospatial/GDAL.h"
#include "Geospatial/Types.h"
#include "Logger/Logger.h"
#include "QueryEngine/ResultSet.h"
#include "Shared/InlineNullValues.h"

namespace import_export {

namespace {

constexpr int64_t kRowGroupRowCount = 65536;

void throw_if_error(const arrow::Status& status, const std::string& what) {
  if (!status.ok()) {
    throw std::runtime_error("Parquet export: " + what + " failed: " +
                             status.ToString());
  }
}

std::string json_escape(const std::string& in) {
  std::string out;
  out.reserve(in.size() + 2);
  for (const char c : in) {
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (static_cast<unsigned char>(c) < 0x20) {
          char buf[8];
          snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          out += c;
        }
    }
  }
  return out;
}

std::string geojson_type_name(const SQLTypes type) {
  switch (type) {
    case kPOINT:
      return "Point";
    case kLINESTRING:
      return "LineString";
    case kPOLYGON:
      return "Polygon";
    case kMULTIPOINT:
      return "MultiPoint";
    case kMULTILINESTRING:
      return "MultiLineString";
    case kMULTIPOLYGON:
      return "MultiPolygon";
    default:
      return "";
  }
}

// pick the arrow time unit for a heavydb temporal precision (dimension)
// and the multiplier that converts stored values into that unit;
// non-standard precisions are scaled into nanoseconds
arrow::TimeUnit::type temporal_unit_for_dimension(const int dimension,
                                                  int64_t& multiplier) {
  switch (dimension) {
    case 0:
      multiplier = 1;
      return arrow::TimeUnit::SECOND;
    case 3:
      multiplier = 1;
      return arrow::TimeUnit::MILLI;
    case 6:
      multiplier = 1;
      return arrow::TimeUnit::MICRO;
    case 9:
      multiplier = 1;
      return arrow::TimeUnit::NANO;
    default:
      CHECK_GE(dimension, 0);
      CHECK_LE(dimension, 9);
      multiplier = 1;
      for (int i = dimension; i < 9; i++) {
        multiplier *= 10;
      }
      return arrow::TimeUnit::NANO;
  }
}

std::shared_ptr<arrow::DataType> arrow_type_for(const SQLTypeInfo& ti,
                                                const std::string& column_name) {
  switch (ti.get_type()) {
    case kBOOLEAN:
      return arrow::boolean();
    case kTINYINT:
      return arrow::int8();
    case kSMALLINT:
      return arrow::int16();
    case kINT:
      return arrow::int32();
    case kBIGINT:
      return arrow::int64();
    case kFLOAT:
      return arrow::float32();
    case kDOUBLE:
    case kNUMERIC:
    case kDECIMAL:
      // decimal scaled-integer storage is converted to double on append
      return arrow::float64();
    case kCHAR:
    case kVARCHAR:
    case kTEXT:
      return arrow::utf8();
    case kTIME: {
      int64_t multiplier{1};
      const auto unit = temporal_unit_for_dimension(ti.get_dimension(), multiplier);
      if (unit == arrow::TimeUnit::SECOND || unit == arrow::TimeUnit::MILLI) {
        return arrow::time32(unit);
      }
      return arrow::time64(unit);
    }
    case kTIMESTAMP: {
      int64_t multiplier{1};
      const auto unit = temporal_unit_for_dimension(ti.get_dimension(), multiplier);
      return arrow::timestamp(unit);
    }
    case kDATE:
      return arrow::date32();
    case kPOINT:
    case kLINESTRING:
    case kPOLYGON:
    case kMULTIPOINT:
    case kMULTILINESTRING:
    case kMULTIPOLYGON:
    case kGEOMETRY:
      // GeoParquet 1.x WKB encoding
      return arrow::binary();
    default:
      break;
  }
  throw std::runtime_error("Column '" + column_name + "' has unsupported type '" +
                           ti.get_type_name() + "' for file type 'Parquet'");
}

void append_geo_wkb(arrow::BinaryBuilder* builder,
                    const Geospatial::GeoBase& geo,
                    const std::string& column_name) {
  std::vector<uint8_t> wkb;
  if (!geo.getWkb(wkb)) {
    throw std::runtime_error("Parquet export: WKB conversion failed for column '" +
                             column_name + "'");
  }
  throw_if_error(
      builder->Append(wkb.data(), static_cast<int32_t>(wkb.size())), "geometry append");
}

void append_geo_target_value(arrow::BinaryBuilder* builder,
                             const GeoTargetValue& geo_tv,
                             const std::string& column_name) {
  if (!geo_tv.is_initialized()) {
    throw_if_error(builder->AppendNull(), "geometry append null");
    return;
  }
  // dispatch on the variant content rather than the column type so that
  // generic kGEOMETRY columns (per-value concrete types) work too
  const auto& geo_variant = geo_tv.get();
  if (const auto point_tv = boost::get<GeoPointTargetValue>(&geo_variant)) {
    CHECK(point_tv->coords);
    Geospatial::GeoPoint point(*point_tv->coords);
    append_geo_wkb(builder, point, column_name);
  } else if (const auto multipoint_tv =
                 boost::get<GeoMultiPointTargetValue>(&geo_variant)) {
    CHECK(multipoint_tv->coords);
    Geospatial::GeoMultiPoint multipoint(*multipoint_tv->coords);
    append_geo_wkb(builder, multipoint, column_name);
  } else if (const auto linestring_tv =
                 boost::get<GeoLineStringTargetValue>(&geo_variant)) {
    CHECK(linestring_tv->coords);
    Geospatial::GeoLineString linestring(*linestring_tv->coords);
    append_geo_wkb(builder, linestring, column_name);
  } else if (const auto multilinestring_tv =
                 boost::get<GeoMultiLineStringTargetValue>(&geo_variant)) {
    CHECK(multilinestring_tv->coords);
    CHECK(multilinestring_tv->linestring_sizes);
    Geospatial::GeoMultiLineString multilinestring(
        *multilinestring_tv->coords, *multilinestring_tv->linestring_sizes);
    append_geo_wkb(builder, multilinestring, column_name);
  } else if (const auto polygon_tv = boost::get<GeoPolyTargetValue>(&geo_variant)) {
    CHECK(polygon_tv->coords);
    CHECK(polygon_tv->ring_sizes);
    Geospatial::GeoPolygon polygon(*polygon_tv->coords, *polygon_tv->ring_sizes);
    append_geo_wkb(builder, polygon, column_name);
  } else if (const auto multipolygon_tv =
                 boost::get<GeoMultiPolyTargetValue>(&geo_variant)) {
    CHECK(multipolygon_tv->coords);
    CHECK(multipolygon_tv->ring_sizes);
    CHECK(multipolygon_tv->poly_rings);
    Geospatial::GeoMultiPolygon multipolygon(*multipolygon_tv->coords,
                                             *multipolygon_tv->ring_sizes,
                                             *multipolygon_tv->poly_rings);
    append_geo_wkb(builder, multipolygon, column_name);
  } else {
    throw std::runtime_error("Parquet export: unexpected geometry value in column '" +
                             column_name + "'");
  }
}

// fallback for geometry values that arrive as WKT strings rather than
// GeoTargetValue (e.g. results of geo constructors in the select list)
void append_geo_wkt_string(arrow::BinaryBuilder* builder,
                           const std::string& wkt,
                           const std::string& column_name) {
  auto geo = Geospatial::GeoTypesFactory::createGeoType(
      wkt, /*validate_with_geos_if_available=*/false);
  if (!geo) {
    throw std::runtime_error("Parquet export: failed to parse WKT in column '" +
                             column_name + "'");
  }
  append_geo_wkb(builder, *geo, column_name);
}

}  // namespace

QueryExporterParquet::QueryExporterParquet() : QueryExporter(FileType::kParquet) {}

QueryExporterParquet::~QueryExporterParquet() {}

void QueryExporterParquet::beginExport(
    const std::string& file_path,
    const std::string& layer_name,
    const CopyParams& copy_params,
    const std::vector<TargetMetaInfo>& column_infos,
    const FileCompression file_compression,
    const ArrayNullHandling array_null_handling) {
  validateFileExtensions(file_path, "Parquet", {".parquet"});

  if (file_compression != FileCompression::kNone) {
    // parquet compression is internal to the format (snappy per column
    // chunk); wrapping the file in gzip/zip would corrupt it for readers
    throw std::runtime_error(
        "Compression not supported for file type 'Parquet' (parquet uses internal "
        "snappy compression)");
  }

  // lazy init GDAL (Geospatial::GeoTypes WKB conversion is OGR-based)
  Geospatial::GDAL::init();

  // build arrow schema and geo metadata
  std::vector<std::shared_ptr<arrow::Field>> fields;
  std::string primary_geo_column;
  std::string geo_columns_json;
  int column_index = 0;
  for (auto const& column_info : column_infos) {
    const auto column_name = safeColumnName(column_info.get_resname(), column_index + 1);
    const auto& ti = column_info.get_type_info();
    auto data_type = arrow_type_for(ti, column_name);
    fields.push_back(arrow::field(column_name, data_type, ti.get_notnull() == false));
    column_types_.push_back(ti);

    int64_t multiplier{1};
    if (ti.get_type() == kTIME || ti.get_type() == kTIMESTAMP) {
      temporal_unit_for_dimension(ti.get_dimension(), multiplier);
    }
    temporal_multipliers_.push_back(multiplier);

    if (ti.is_geometry()) {
      if (primary_geo_column.empty()) {
        primary_geo_column = column_name;
      }
      const auto srid = ti.get_output_srid();
      if (srid > 0 && srid != 4326) {
        // valid PROJJSON construction is projection-library territory;
        // omitting crs declares the spec default (EPSG:4326), so warn loudly
        LOG(WARNING) << "Parquet export: geo column '" << column_name << "' has SRID "
                     << srid << " but crs metadata will be omitted (readers will "
                     << "assume EPSG:4326). Use ST_SetSRID(..., 4326) in the query "
                     << "to reproject before export.";
      }
      if (!geo_columns_json.empty()) {
        geo_columns_json += ",";
      }
      geo_columns_json += "\"" + json_escape(column_name) + "\":{";
      geo_columns_json += "\"encoding\":\"WKB\"";
      const auto type_name = geojson_type_name(ti.get_type());
      if (type_name.empty()) {
        // generic GEOMETRY column: spec permits empty list for unknown types
        geo_columns_json += ",\"geometry_types\":[]";
      } else {
        geo_columns_json += ",\"geometry_types\":[\"" + type_name + "\"]";
      }
      geo_columns_json += ",\"edges\":\"planar\"";
      geo_columns_json += "}";
    }
    column_index++;
  }

  std::shared_ptr<const arrow::KeyValueMetadata> kv_metadata;
  if (!primary_geo_column.empty()) {
    std::string geo_json = "{\"version\":\"1.1.0\",\"primary_column\":\"" +
                           json_escape(primary_geo_column) + "\",\"columns\":{" +
                           geo_columns_json + "}}";
    kv_metadata = arrow::KeyValueMetadata::Make({"geo"}, {geo_json});
  }

  schema_ = arrow::schema(fields, kv_metadata);

  // open output file
  auto sink_result = arrow::io::FileOutputStream::Open(file_path);
  if (!sink_result.ok()) {
    throw std::runtime_error("Failed to create file '" + file_path +
                             "': " + sink_result.status().ToString());
  }
  sink_ = sink_result.ValueOrDie();

  auto writer_properties = parquet::WriterProperties::Builder()
                               .compression(parquet::Compression::SNAPPY)
                               ->build();

  auto writer_result = parquet::arrow::FileWriter::Open(
      *schema_, arrow::default_memory_pool(), sink_, writer_properties);
  if (!writer_result.ok()) {
    throw std::runtime_error("Parquet export: failed to open writer: " +
                             writer_result.status().ToString());
  }
  writer_ = std::move(writer_result).ValueOrDie();
  writer_open_ = true;

  // write the geo metadata into the parquet footer kv-metadata explicitly:
  // schema-level metadata propagation alone depends on the writer's
  // store_schema behavior, which varies across arrow versions
  if (kv_metadata) {
    throw_if_error(writer_->AddKeyValueMetadata(kv_metadata), "geo metadata write");
  }

  // create one builder per column
  builders_.clear();
  for (const auto& field : fields) {
    std::unique_ptr<arrow::ArrayBuilder> builder;
    throw_if_error(
        arrow::MakeBuilder(arrow::default_memory_pool(), field->type(), &builder),
        "builder creation for column '" + field->name() + "'");
    builders_.push_back(std::move(builder));
  }

  rows_in_batch_ = 0;

  LOG(INFO) << "Exporting to parquet file '" << file_path << "'";
}

void QueryExporterParquet::flushBatch() {
  if (rows_in_batch_ == 0) {
    return;
  }
  std::vector<std::shared_ptr<arrow::ChunkedArray>> columns;
  columns.reserve(builders_.size());
  for (auto& builder : builders_) {
    std::shared_ptr<arrow::Array> array;
    throw_if_error(builder->Finish(&array), "array finish");
    columns.push_back(std::make_shared<arrow::ChunkedArray>(array));
    builder->Reset();
  }
  auto table = arrow::Table::Make(schema_, columns, rows_in_batch_);
  throw_if_error(writer_->WriteTable(*table, rows_in_batch_), "table write");
  rows_in_batch_ = 0;
}

void QueryExporterParquet::exportResults(
    const std::vector<AggregatedResult>& query_results) {
  for (auto const& agg_result : query_results) {
    auto results = agg_result.rs;
    auto const& targets = agg_result.targets_meta;

    // return geo as raw coordinate data, same as the GDAL exporter
    results->setGeoReturnType(ResultSet::GeoReturnType::GeoTargetValue);

    while (true) {
      auto const crt_row = results->getNextRow(true, true);
      if (crt_row.empty()) {
        break;
      }

      for (size_t i = 0; i < results->colCount(); ++i) {
        auto const& tv = crt_row[i];
        auto const& ti = targets[i].get_type_info();
        const auto column_name = safeColumnName(targets[i].get_resname(), i + 1);
        auto* builder = builders_[i].get();
        const int64_t temporal_multiplier = temporal_multipliers_[i];

        if (ti.is_geometry()) {
          auto* binary_builder = static_cast<arrow::BinaryBuilder*>(builder);
          if (const auto geo_tv = boost::get<GeoTargetValue>(&tv)) {
            append_geo_target_value(binary_builder, *geo_tv, column_name);
          } else if (const auto scalar_tv = boost::get<ScalarTargetValue>(&tv)) {
            // WKT string fallback for geo-valued expressions
            const auto s = boost::get<NullableString>(scalar_tv);
            if (!s || boost::get<void*>(s)) {
              throw_if_error(binary_builder->AppendNull(), "geometry append null");
            } else {
              const auto s_notnull = boost::get<std::string>(s);
              CHECK(s_notnull);
              append_geo_wkt_string(binary_builder, *s_notnull, column_name);
            }
          } else {
            throw std::runtime_error(
                "Parquet export: unexpected value type in geometry column '" +
                column_name + "'");
          }
          continue;
        }

        const auto scalar_tv = boost::get<ScalarTargetValue>(&tv);
        if (!scalar_tv) {
          throw std::runtime_error("Parquet export: column '" + column_name +
                                   "' has unsupported value kind (arrays are not "
                                   "supported for file type 'Parquet')");
        }

        bool appended = false;
        if (const auto iptr = boost::get<int64_t>(scalar_tv)) {
          const int64_t int_val = *iptr;
          switch (ti.get_type()) {
            case kBOOLEAN:
              if (int_val == NULL_BOOLEAN) {
                throw_if_error(builder->AppendNull(), "append null");
              } else {
                throw_if_error(
                    static_cast<arrow::BooleanBuilder*>(builder)->Append(int_val != 0),
                    "boolean append");
              }
              break;
            case kTINYINT:
              if (int_val == NULL_TINYINT) {
                throw_if_error(builder->AppendNull(), "append null");
              } else {
                throw_if_error(static_cast<arrow::Int8Builder*>(builder)->Append(
                                   static_cast<int8_t>(int_val)),
                               "int8 append");
              }
              break;
            case kSMALLINT:
              if (int_val == NULL_SMALLINT) {
                throw_if_error(builder->AppendNull(), "append null");
              } else {
                throw_if_error(static_cast<arrow::Int16Builder*>(builder)->Append(
                                   static_cast<int16_t>(int_val)),
                               "int16 append");
              }
              break;
            case kINT:
              if (int_val == NULL_INT) {
                throw_if_error(builder->AppendNull(), "append null");
              } else {
                throw_if_error(static_cast<arrow::Int32Builder*>(builder)->Append(
                                   static_cast<int32_t>(int_val)),
                               "int32 append");
              }
              break;
            case kBIGINT:
              if (int_val == NULL_BIGINT) {
                throw_if_error(builder->AppendNull(), "append null");
              } else {
                throw_if_error(
                    static_cast<arrow::Int64Builder*>(builder)->Append(int_val),
                    "int64 append");
              }
              break;
            case kTIME:
              if (int_val == NULL_BIGINT) {
                throw_if_error(builder->AppendNull(), "append null");
              } else if (ti.get_dimension() == 0 || ti.get_dimension() == 3) {
                throw_if_error(static_cast<arrow::Time32Builder*>(builder)->Append(
                                   static_cast<int32_t>(int_val * temporal_multiplier)),
                               "time32 append");
              } else {
                throw_if_error(static_cast<arrow::Time64Builder*>(builder)->Append(
                                   int_val * temporal_multiplier),
                               "time64 append");
              }
              break;
            case kTIMESTAMP:
              if (int_val == NULL_BIGINT) {
                throw_if_error(builder->AppendNull(), "append null");
              } else {
                throw_if_error(static_cast<arrow::TimestampBuilder*>(builder)->Append(
                                   int_val * temporal_multiplier),
                               "timestamp append");
              }
              break;
            case kDATE:
              if (int_val == NULL_BIGINT) {
                throw_if_error(builder->AppendNull(), "append null");
              } else {
                // heavydb dates are seconds since epoch at midnight
                throw_if_error(static_cast<arrow::Date32Builder*>(builder)->Append(
                                   static_cast<int32_t>(int_val / 86400)),
                               "date32 append");
              }
              break;
            case kDECIMAL:
            case kNUMERIC:
              if (int_val == NULL_BIGINT) {
                throw_if_error(builder->AppendNull(), "append null");
              } else {
                const double scale =
                    std::pow(10.0, static_cast<double>(ti.get_scale()));
                throw_if_error(static_cast<arrow::DoubleBuilder*>(builder)->Append(
                                   static_cast<double>(int_val) / scale),
                               "decimal append");
              }
              break;
            default:
              throw std::runtime_error("Parquet export: unexpected integer value for "
                                       "column '" +
                                       column_name + "' of type '" + ti.get_type_name() +
                                       "'");
          }
          appended = true;
        } else if (const auto dptr = boost::get<double>(scalar_tv)) {
          const double real_val = *dptr;
          bool is_null;
          if (ti.get_type() == kFLOAT) {
            is_null = (real_val == NULL_FLOAT);
          } else {
            is_null = (real_val == NULL_DOUBLE);
          }
          if (is_null) {
            throw_if_error(builder->AppendNull(), "append null");
          } else if (ti.get_type() == kFLOAT) {
            throw_if_error(static_cast<arrow::FloatBuilder*>(builder)->Append(
                               static_cast<float>(real_val)),
                           "float append");
          } else {
            throw_if_error(
                static_cast<arrow::DoubleBuilder*>(builder)->Append(real_val),
                "double append");
          }
          appended = true;
        } else if (const auto fptr = boost::get<float>(scalar_tv)) {
          CHECK_EQ(kFLOAT, ti.get_type());
          const float real_val = *fptr;
          if (real_val == NULL_FLOAT) {
            throw_if_error(builder->AppendNull(), "append null");
          } else {
            throw_if_error(
                static_cast<arrow::FloatBuilder*>(builder)->Append(real_val),
                "float append");
          }
          appended = true;
        } else {
          const auto s = boost::get<NullableString>(scalar_tv);
          const bool is_null = !s || boost::get<void*>(s);
          auto* string_builder = static_cast<arrow::StringBuilder*>(builder);
          if (is_null) {
            throw_if_error(string_builder->AppendNull(), "append null");
          } else {
            const auto s_notnull = boost::get<std::string>(s);
            CHECK(s_notnull);
            throw_if_error(
                string_builder->Append(s_notnull->data(),
                                       static_cast<int32_t>(s_notnull->size())),
                "string append");
          }
          appended = true;
        }
        CHECK(appended);
      }

      rows_in_batch_++;
      if (rows_in_batch_ >= kRowGroupRowCount) {
        flushBatch();
      }
    }
  }
}

void QueryExporterParquet::endExport() {
  flushBatch();
  if (writer_open_) {
    throw_if_error(writer_->Close(), "writer close");
    writer_open_ = false;
  }
  if (sink_) {
    throw_if_error(sink_->Close(), "file close");
  }
}

}  // namespace import_export
