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
  void populateChunkBuffers(const ChunkToBufferMap& required_buffers,
                            const ChunkToBufferMap& optional_buffers) override;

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

  void reserveIndexBuffer(const ChunkKey& chunk_key,
                          const ColumnDescriptor* columnm,
                          int fragment_id,
                          const std::map<ChunkKey, AbstractBuffer*>& buffers,
                          std::shared_ptr<ChunkMetadata> md);

  std::unique_ptr<int8_t[]> readRemoteDataSource(const std::string& column_name,
                                                 int64_t remote_starting_row,
                                                 int32_t num_rows,
                                                 int64_t num_bytes,
                                                 SQLTypes sql_type);

  void processChunkbuffer(const std::map<ChunkKey, AbstractBuffer*>& required_buffers,
                          const ColumnDescriptor* column_descriptor,
                          const ChunkKey& key);

  const int db_id_;
  const ForeignTable* foreign_table_;

  // The following members keep meta data state between populate metadata and populate
  // chunks
  //
  std::map<ChunkKey, std::shared_ptr<ChunkMetadata>> chunk_metadata_map_;

  // map the starting row of the record in the remote db loaded into a
  // fragment.  Used in the limit portion of the select statement executed
  // against the remote db. The key is the fragment id
  std::map<int, int64_t> fragment_remote_db_rownumber_start_;

  // Ordered vector of the columns in the remote db table.
  // Used to construct the remote db select statment.
  std::vector<std::string> remote_column_names_;
};
}  // namespace foreign_storage
