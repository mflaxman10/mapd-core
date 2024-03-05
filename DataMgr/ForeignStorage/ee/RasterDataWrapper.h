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

#pragma once

#include <set>
#include <string_view>
#include "DataMgr/ForeignStorage/AbstractFileStorageDataWrapper.h"
#include "DataMgr/ForeignStorage/ForeignDataWrapper.h"
#include "DataMgr/ForeignStorage/ForeignStorageException.h"
#include "ImportExport/Importer.h"
#include "ImportExport/RasterImporter.h"

namespace foreign_storage {

class RasterDataWrapper : public AbstractFileStorageDataWrapper {
 public:
  inline static const std::string RASTER_WIDTH_KEY = "RASTER_WIDTH";
  inline static const std::string RASTER_HEIGHT_KEY = "RASTER_HEIGHT";
  inline static const std::string RASTER_POINT_ANGLE_KEY = "RASTER_POINT_COMPUTE_ANGLE";

  struct ChunkSize {
    ChunkSize(int32_t x, int32_t y, int32_t w, int32_t h)
        : x_offset(x), y_offset(y), width(w), height(h), num_pixels(width * height) {
      CHECK_GT(width, 0);
      CHECK_GT(height, 0);
      CHECK_GE(x_offset, 0);
      CHECK_GE(y_offset, 0);
    }
    const int32_t x_offset, y_offset, width, height, num_pixels;
  };

  struct Shape {
    Shape(int32_t w, int32_t h) : width(w), height(h) {
      CHECK_GT(width, 0);
      CHECK_GT(height, 0);
    }
    const int32_t width, height;
    int32_t getNumPixels() const { return width * height; }
  };

  // Raster and Chunk dimensions represent the same data, but are unaliased for API type
  // safety.
  struct RasterShape : public Shape {
    using Shape::Shape;
  };

  struct ChunkShape : public Shape {
    using Shape::Shape;
  };

  struct InvalidIntOptionException : public ForeignStorageException {
    InvalidIntOptionException(const std::string& table,
                              const std::string& option,
                              const std::string& value)
        : ForeignStorageException("Foreign table '" + table + "' with " + option + "='" +
                                  value + "': " + option +
                                  " must be an integer value greater than zero") {}
  };

  struct ColumnTypeMismatchException : public ForeignStorageException {
    ColumnTypeMismatchException(std::string msg) : ForeignStorageException(msg) {}
  };

  RasterDataWrapper();
  RasterDataWrapper(const int db_id,
                    const ForeignTable* foreign_table,
                    const UserMapping* user_mapping);
  void populateChunkMetadata(ChunkMetadataVector& chunk_metadata_vector) override;
  void populateChunkBuffers(const ChunkToBufferMap& required_buffers,
                            const ChunkToBufferMap& optional_buffers,
                            AbstractBuffer* delete_buffer = nullptr) override;
  std::string getSerializedDataWrapper() const override;
  void restoreDataWrapperInternals(const std::string& file_path,
                                   const ChunkMetadataVector& chunk_metadata) override;
  bool isRestored() const override;
  void validateSchema(const std::list<ColumnDescriptor>& columns,
                      const ForeignTable* foreign_table) const override;
  void validateServerOptions(const ForeignServer* foreign_server) const override;
  void validateTableOptions(const ForeignTable* foreign_table) const override;
  const std::set<std::string_view>& getSupportedTableOptions() const override;
  void validateUserMappingOptions(const UserMapping* user_mapping,
                                  const ForeignServer* foreign_server) const override;
  const std::set<std::string_view>& getSupportedUserMappingOptions() const override;
  ChunkMetadataVector getCurrentMetadata() const;

 private:
  static const std::set<std::string_view> supported_table_options_;
  static const std::set<std::string_view> supported_user_mapping_options_;

  static void validatePointColumnTypes(const std::list<ColumnDescriptor>& columns,
                                       const ForeignTable* foreign_table);
  static void validateComputeAngleColumnType(const std::list<ColumnDescriptor>& columns,
                                             const ForeignTable* foreign_table);

  std::unique_ptr<import_export::TypedImportBuffer> importBandChunk(
      const ColumnDescriptor* cd,
      const ChunkSize& chunk_size,
      const import_export::CopyParams& copy_params,
      const int32_t band_idx);

  std::unique_ptr<import_export::TypedImportBuffer> importPointChunk(
      const std::vector<const ColumnDescriptor*>& cd,
      const ChunkSize& chunk_size,
      const import_export::CopyParams& copy_params,
      const int32_t point_idx);

  void initializeChunkSizes(const RasterShape& raster_shape,
                            const ChunkShape& chunk_shape,
                            int32_t num_fragments);

  std::string getFilePath() const;
  int32_t getChunkWidth() const;
  int32_t getChunkHeight() const;
  import_export::RasterImporter::PointType getPointType() const;
  import_export::RasterPointType getRasterPointType() const;
  bool hasComputeAngle() const;

  void validateHeight(const ForeignTable*) const;
  void validateWidth(const ForeignTable*) const;

  void initializeMetadataMap(int32_t num_fragments);
  void initializeColumns();
  RasterShape getRasterShape() const;

  // TODO(Misiu): It would be good to turn these all into const references, except
  // that the ForeignDataWrapperFactory expects to create "abstract" wrappers with no
  // foreign table attached.
  const int32_t db_id_;
  const ForeignTable* foreign_table_;
  const UserMapping* user_mapping_;

  import_export::RasterImporter raster_importer_;
  std::vector<const ColumnDescriptor*> cds_;
  std::vector<ChunkSize> chunk_sizes_;

  std::map<ChunkKey, std::shared_ptr<ChunkMetadata>> chunk_metadata_map_;

  int32_t num_point_columns_{0};
};
}  // namespace foreign_storage
