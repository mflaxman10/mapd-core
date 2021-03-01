/*
 * Copyright 2020 OmniSci, Inc.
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

#include <map>
#include <vector>

#include "Catalog/Catalog.h"
#include "Catalog/ForeignTable.h"
#include "DataMgr/Chunk/Chunk.h"
#include "DataMgr/ForeignStorage/ForeignDataWrapper.h"

namespace foreign_storage {

class OdbcDataWrapper : public ForeignDataWrapper {
 public:
  OdbcDataWrapper();
  OdbcDataWrapper(const int db_id, const ForeignTable* foreign_table);

  void populateChunkMetadata(ChunkMetadataVector& chunk_metadata_vector) override;
  void populateChunkBuffers(
      std::map<ChunkKey, AbstractBuffer*>& required_buffers,
      std::map<ChunkKey, AbstractBuffer*>& optional_buffers) override;

  void serializeDataWrapperInternals(const std::string& file_path) const override;
  void restoreDataWrapperInternals(const std::string& file_path,
                                   const ChunkMetadataVector& chunk_metadata) override;
  bool isRestored() const override;
  std::optional<std::string> getDbConnectionStr() const;
  std::optional<std::string> getDbSelect() const;

  void validateServerOptions(const ForeignServer* foreign_server) const override;

  void validateTableOptions(const ForeignTable* foreign_table) const override;

  const std::set<std::string_view>& getSupportedTableOptions() const override;

  void validateUserMappingOptions(const UserMapping* user_mapping,
                                  const ForeignServer* foreign_server) const override;

  const std::set<std::string_view>& getSupportedUserMappingOptions() const override;

  inline static const std::string ODBC_DSN_KEY = "ODBC_DSN";
  inline static const std::string ODBC_SELECT_KEY = "SQL_SELECT";

 private:
  static const std::set<std::string_view> supported_table_options_;
  static const std::set<std::string_view> supported_server_options_;
  static const std::set<std::string_view> supported_user_mapping_options_;

  void reserve_index_buffer(const ChunkKey& chunk_key,
                            const ColumnDescriptor* columnm,
                            int fragment_id,
                            const std::map<ChunkKey, AbstractBuffer*>& buffers,
                            std::shared_ptr<ChunkMetadata> md);

  const int db_id_;
  const ForeignTable* foreign_table_;
  std::map<ChunkKey, std::shared_ptr<ChunkMetadata>> chunk_metadata_map_;
};
}  // namespace foreign_storage
