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

#include "ODBC/OdbcDataWrapper.h"

namespace foreign_storage {

void OdbcDataWrapper::validateOptions(const ForeignTable* foreign_table) {}

std::vector<std::string_view> OdbcDataWrapper::getSupportedOptions() {
  return std::vector<std::string_view>{supported_options_.begin(),
                                       supported_options_.end()};
}

OdbcDataWrapper::OdbcDataWrapper(const int db_id, const ForeignTable* foreign_table)
    : db_id_(db_id), foreign_table_(foreign_table) {}

void OdbcDataWrapper::populateChunkMetadata(ChunkMetadataVector& chunk_metadata_vector) {}

void OdbcDataWrapper::populateChunkBuffers(
    std::map<ChunkKey, AbstractBuffer*>& required_buffers,
    std::map<ChunkKey, AbstractBuffer*>& optional_buffers) {}

void OdbcDataWrapper::serializeDataWrapperInternals(const std::string& file_path) const {}
void OdbcDataWrapper::restoreDataWrapperInternals(
    const std::string& file_path,
    const ChunkMetadataVector& chunk_metadata) {}
bool OdbcDataWrapper::isRestored() const {
  return false;
}

std::optional<std::string> OdbcDataWrapper::getDbConnectionStr() const {
  auto& server_options = foreign_table_->foreign_server->options;
  auto entry = server_options.find(ForeignServer::ODBC_DSN_KEY);
  if (entry == server_options.end()) {
    return {};
  }
  return {entry->second};
}

std::optional<std::string> OdbcDataWrapper::getDbSelect() const {
  auto& server_options = foreign_table_->foreign_server->options;
  auto entry = server_options.find(ForeignTable::ODBC_SELECT_KEY);
  if (entry == server_options.end()) {
    return {};
  }
  return {entry->second};
}

void populateChunks(std::map<int, Chunk_NS::Chunk>& column_id_to_chunk_map,
                    int fragment_id) {}
}  // namespace foreign_storage
