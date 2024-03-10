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
#include "ImportExport/RasterImporter.h"

namespace foreign_storage {

using UnprojectedLon = int32_t;
using UnprojectedLat = int32_t;
using ProjectedLon = double_t;
using ProjectedLat = double_t;
using UnprojectedPoint = std::pair<UnprojectedLon, UnprojectedLat>;
using ProjectedPoint = std::pair<ProjectedLon, ProjectedLat>;

class RasterDataWrapper : public AbstractFileStorageDataWrapper {
 public:
  inline static const std::string RASTER_WIDTH_KEY = "RASTER_WIDTH";
  inline static const std::string RASTER_HEIGHT_KEY = "RASTER_HEIGHT";
  inline static const std::string RASTER_POINT_ANGLE_KEY = "RASTER_POINT_COMPUTE_ANGLE";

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

  std::string getFilePath() const;
  int32_t getChunkWidth() const;
  int32_t getChunkHeight() const;
  import_export::RasterImporter::PointType getPointType() const;
  bool hasComputeAngle() const;
  RasterShape getRasterShape() const;
  bool isPointColumn(int32_t column_idx) const;
  bool isAngleColumn(int32_t column_idx) const;

  void validateHeight(const ForeignTable*) const;
  void validateWidth(const ForeignTable*) const;

  std::pair<ProjectedPoint, ProjectedPoint> getPointChunkMinMax(
      const import_export::RasterImporter::ChunkBoundingBox& chunk_box) const;
  std::pair<std::shared_ptr<ChunkMetadata>, std::shared_ptr<ChunkMetadata>>
  createPointChunkMetadata(const ChunkKey& first_key,
                           const SQLTypeInfo& first_type,
                           const ChunkKey& second_key,
                           const SQLTypeInfo& second_type) const;

  void initializeMetadataMap(int32_t num_fragments);
  void initializeColumns();

  void importBandChunk(AbstractBuffer* buffer, const ChunkKey& key);
  void importPointChunk(AbstractBuffer* buffer, const ChunkKey& key);

  import_export::RasterImporter::CoordBuffers& getCoords(
      const import_export::RasterImporter::ChunkBoundingBox& chunk_box,
      const int32_t frag_id);

  void initializeChunkBoundingBoxes(const RasterShape& raster_shape,
                                    const ChunkShape& chunk_shape,
                                    int32_t num_fragments);

  void cacheMetadata(const ChunkKey& key, const std::shared_ptr<ChunkMetadata>& meta);

  // TODO(Misiu): It would be good to turn these all into const references, except
  // that the ForeignDataWrapperFactory expects to create "abstract" wrappers with no
  // foreign table attached.
  const int32_t db_id_;
  const ForeignTable* foreign_table_;
  const UserMapping* user_mapping_;

  import_export::RasterImporter raster_importer_;
  std::vector<const ColumnDescriptor*> cds_;
  std::vector<import_export::RasterImporter::ChunkBoundingBox> chunk_bounding_boxes_;
  std::map<UnprojectedPoint, import_export::RasterImporter::CoordBuffers> cached_coords_;
  std::map<ChunkKey, std::shared_ptr<ChunkMetadata>> chunk_metadata_map_;

  int32_t num_point_columns_{0};
};
}  // namespace foreign_storage
