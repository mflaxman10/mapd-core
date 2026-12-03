#pragma once

#include <memory>
#include <vector>

#include <ImportExport/QueryExporter.h>

#include "Shared/sqltypes.h"

namespace arrow {
class ArrayBuilder;
class Schema;
namespace io {
class OutputStream;
}
}  // namespace arrow

namespace parquet {
namespace arrow {
class FileWriter;
}
}  // namespace parquet

namespace import_export {

// GeoParquet 1.1 exporter: columns written as native parquet types,
// geometry columns as BYTE_ARRAY WKB, with the "geo" key-value metadata
// in the file footer. Arrow schema kv-metadata is propagated into the
// parquet footer by parquet::arrow::FileWriter.
class QueryExporterParquet : public QueryExporter {
 public:
  QueryExporterParquet();
  ~QueryExporterParquet() override;

  void beginExport(const std::string& file_path,
                   const std::string& layer_name,
                   const CopyParams& copy_params,
                   const std::vector<TargetMetaInfo>& column_infos,
                   const FileCompression file_compression,
                   const ArrayNullHandling array_null_handling) final;
  void exportResults(const std::vector<AggregatedResult>& query_results) final;
  void endExport() final;

 private:
  std::shared_ptr<arrow::Schema> schema_;
  std::shared_ptr<arrow::io::OutputStream> sink_;
  std::unique_ptr<parquet::arrow::FileWriter> writer_;
  std::vector<std::unique_ptr<arrow::ArrayBuilder>> builders_;
  std::vector<SQLTypeInfo> column_types_;
  // scale factor to convert stored temporal values into the arrow unit
  std::vector<int64_t> temporal_multipliers_;
  int64_t rows_in_batch_{0};
  bool writer_open_{false};

  void flushBatch();
};

}  // namespace import_export
