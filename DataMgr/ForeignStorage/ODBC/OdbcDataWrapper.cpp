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

#include "Shared/misc.h"

namespace foreign_storage {

OdbcDataWrapper::OdbcDataWrapper() : db_id_(-1), foreign_table_(nullptr) {}

OdbcDataWrapper::OdbcDataWrapper(const int db_id, const ForeignTable* foreign_table)
    : db_id_(db_id), foreign_table_(foreign_table) {}

void OdbcDataWrapper::validateServerOptions(const ForeignServer* foreign_server) const {
  const auto& options = foreign_server->options;
  for (const auto& entry : options) {
    if (!shared::contains(supported_server_options_, entry.first)) {
      throw std::runtime_error{"Invalid foreign server option \"" + entry.first +
                               "\". Option must be one of the following: " +
                               join(supported_server_options_, ", ") + "."};
    }
  }

  if (options.find(ODBC_DSN_KEY) == options.end()) {
    throw std::runtime_error{"Foreign server options must contain a value for \"" +
                             std::string(ODBC_DSN_KEY) + "\"."};
  }
}

void OdbcDataWrapper::validateTableOptions(const ForeignTable* foreign_table) const {
  if (foreign_table->options.find(ODBC_SELECT_KEY) == foreign_table->options.end() ||
      foreign_table->options.find(ODBC_SELECT_KEY)->second.empty()) {
    throw std::runtime_error{"Foreign server options must contain a value for \"" +
                             std::string(ODBC_SELECT_KEY) + "\"."};
  }
}

const std::set<std::string_view>& OdbcDataWrapper::getSupportedTableOptions() const {
  return supported_table_options_;
}

void OdbcDataWrapper::validateUserMappingOptions(
    const UserMapping* user_mapping,
    const ForeignServer* foreign_server) const {};

const std::set<std::string_view>& OdbcDataWrapper::getSupportedUserMappingOptions()
    const {
  return supported_user_mapping_options_;
}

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
  auto entry = server_options.find(ODBC_DSN_KEY);
  if (entry == server_options.end()) {
    return {};
  }
  return {entry->second};
}

std::optional<std::string> OdbcDataWrapper::getDbSelect() const {
  auto& server_options = foreign_table_->foreign_server->options;
  auto entry = server_options.find(ODBC_SELECT_KEY);
  if (entry == server_options.end()) {
    return {};
  }
  return {entry->second};
}

const std::set<std::string_view> OdbcDataWrapper::supported_table_options_{
    ODBC_SELECT_KEY};
const std::set<std::string_view> OdbcDataWrapper::supported_server_options_{ODBC_DSN_KEY};
const std::set<std::string_view> OdbcDataWrapper::supported_user_mapping_options_{};
}  // namespace foreign_storage
