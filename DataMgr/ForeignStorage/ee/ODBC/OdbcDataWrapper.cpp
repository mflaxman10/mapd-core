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
#include "ForeignDataWrapperShared.h"
#include "ForeignStorageException.h"
#include "odbc_utils.h"

#include "Shared/misc.h"

namespace foreign_storage {

OdbcDataWrapper::OdbcDataWrapper() : db_id_(-1), foreign_table_(nullptr) {}

OdbcDataWrapper::OdbcDataWrapper(const int db_id, const ForeignTable* foreign_table)
    : db_id_(db_id), foreign_table_(foreign_table) {}

void OdbcDataWrapper::validateServerOptions(const ForeignServer* foreign_server) const {
  const auto& options = foreign_server->options;
  for (const auto& entry : options) {
    if (!shared::contains(supported_server_options_, entry.first)) {
      throw ForeignStorageException{"Invalid foreign server option \"" + entry.first +
                                    "\". Option must be one of the following: " +
                                    join(supported_server_options_, ", ") + "."};
    }
  }

  if (options.find(ODBC_DSN_KEY) == options.end()) {
    throw ForeignStorageException{"Foreign server options must contain a value for \"" +
                                  std::string(ODBC_DSN_KEY) + "\"."};
  }
}

void OdbcDataWrapper::validateTableOptions(const ForeignTable* foreign_table) const {
  if (foreign_table->options.find(ODBC_SELECT_KEY) == foreign_table->options.end() ||
      foreign_table->options.find(ODBC_SELECT_KEY)->second.empty()) {
    throw ForeignStorageException{"Foreign server options must contain a value for \"" +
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

std::set<const ColumnDescriptor*> get_columns(
    const std::map<ChunkKey, AbstractBuffer*>& buffers,
    std::shared_ptr<Catalog_Namespace::Catalog> catalog,
    const int32_t table_id,
    const int fragment_id) {
  CHECK(!buffers.empty());
  std::set<const ColumnDescriptor*> columns;
  for (const auto& entry : buffers) {
    CHECK_EQ(fragment_id, entry.first[CHUNK_KEY_FRAGMENT_IDX]);
    const auto column_id = entry.first[CHUNK_KEY_COLUMN_IDX];
    const auto column = catalog->getMetadataForColumnUnlocked(table_id, column_id);
    columns.emplace(column);
  }
  return columns;
}

void OdbcDataWrapper::populateChunkMetadata(ChunkMetadataVector& chunk_metadata_vector) {
  // The FSI model calls populateChunkMetadata 'once' per load of data or during a refresh
  // operation.
  //
  // The ODBC data wrapper doesn't support refresh and therefore
  // populateChunkMetadata is only called prior to an initial load of any data.
  //
  // Allowing this method to throw on most errors, rather than call CHECK.
  //
  // TODO examine error handling implications if implementing refresh

  auto catalog = Catalog_Namespace::SysCatalog::instance().getCatalog(db_id_);

  std::list<ColumnDescriptor const*> columns =
      catalog->getAllColumnMetadataForTableUnlocked(
          foreign_table_->tableId, false, false, true);

  auto db_connection = getDbConnectionStr();
  CHECK(db_connection)
      << "Error db connection string not supplied.  Required for remote ODBC connection";

  std::unique_ptr<OdbcConnection> odbc_connection =
      OdbcConnection::create(db_connection.value());

  auto db_select = getDbSelect();
  CHECK(db_select) << "Error base foreign  select string not supplied. Required for "
                      "remote ODBC connection";

  odbc_connection->validateRemoteMetaData(db_select.value(), columns);

  auto rec_cnt = odbc_connection->getRecordCnt(db_select.value());

  int number_fragments = (rec_cnt / foreign_table_->maxFragRows);
  int rows_remaining = rec_cnt - (foreign_table_->maxFragRows * number_fragments);

  // chunk_metadata_map is used later in populateChunkBuffers
  chunk_metadata_map_.clear();

  for (int frag_num = 0; frag_num <= number_fragments; frag_num++) {
    int num_elements_this_fragment =
        (frag_num == number_fragments) ? rows_remaining : foreign_table_->maxFragRows;
    for (auto column : columns) {
      ChunkKey chunk_key{db_id_, foreign_table_->tableId, column->columnId, frag_num};
      if (column->columnType.is_varlen_indeed()) {
        chunk_key.emplace_back(1);
      }

      auto metadata = std::make_shared<ChunkMetadata>();
      metadata->sqlType = column->columnType;
      metadata->numElements = num_elements_this_fragment;
      metadata->numBytes = metadata->numElements * column->columnType.get_size();
      chunk_metadata_vector.emplace_back(chunk_key, metadata);
      chunk_metadata_map_[chunk_key] = metadata;
    }
  }
}

void OdbcDataWrapper::reserve_index_buffer(
    const ChunkKey& data_chunk_key,
    const ColumnDescriptor* column,
    int fragment_id,
    const std::map<ChunkKey, AbstractBuffer*>& buffers,
    std::shared_ptr<ChunkMetadata> metadata) {
  // TODO This method is a copy of the approach taken in Csv data wrapper and needs to be
  // completed
  throw ForeignStorageException("OdbcDataWrapper::seserve_index_buffer not completed");
  return;
}

void OdbcDataWrapper::populateChunkBuffers(
    std::map<ChunkKey, AbstractBuffer*>& required_buffers,
    std::map<ChunkKey, AbstractBuffer*>& optional_buffers) {
  // TODO complete this method - at the moment it simply allocates chunks
  // for data but doesn't put any data in the chunks.  Will be completed in
  // the next ODBC dw PR.
  auto catalog = Catalog_Namespace::SysCatalog::instance().getCatalog(db_id_);
  CHECK(!required_buffers.empty());

  auto fragment_id = required_buffers.begin()->first[CHUNK_KEY_FRAGMENT_IDX];
  std::set<const ColumnDescriptor*> required_columns =
      get_columns(required_buffers, catalog, foreign_table_->tableId, fragment_id);
  for (auto column : required_columns) {
    std::shared_ptr<ChunkMetadata> metadata;
    ChunkKey chunk_key =
        (column->columnType.is_varlen_indeed())
            ? ChunkKey{db_id_, foreign_table_->tableId, column->columnId, fragment_id, 1}
            : ChunkKey{db_id_, foreign_table_->tableId, column->columnId, fragment_id};
    auto metadata_itr = chunk_metadata_map_.find(chunk_key);
    CHECK(chunk_metadata_map_.end() != metadata_itr);
    metadata = metadata_itr->second;

    if (column->columnType.is_varlen_indeed()) {
      reserve_index_buffer(chunk_key, column, fragment_id, required_buffers, metadata);
    }
    auto buff = required_buffers.find(chunk_key);
    CHECK(required_buffers.end() != buff);
    buff->second->reserve(metadata->numBytes);
  }
}

void OdbcDataWrapper::serializeDataWrapperInternals(const std::string& file_path) const {
  // TODO Doing nothing in this method allows the current test to complete.  Should really
  // be a not implement throw.
}
void OdbcDataWrapper::restoreDataWrapperInternals(
    const std::string& file_path,
    const ChunkMetadataVector& chunk_metadata) {
  throw ForeignStorageException{
      "OdbcDataWrapper::restoreDataWrapperInternal not implement"};
}
bool OdbcDataWrapper::isRestored() const {
  throw ForeignStorageException("OdbcDataWrapper::isRetored not implement");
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
  auto entry = foreign_table_->options.find(ODBC_SELECT_KEY);
  if (entry == foreign_table_->options.end()) {
    return {};
  }
  return {entry->second};
}

const std::set<std::string_view> OdbcDataWrapper::supported_table_options_{
    ODBC_SELECT_KEY};
const std::set<std::string_view> OdbcDataWrapper::supported_server_options_{ODBC_DSN_KEY};
const std::set<std::string_view> OdbcDataWrapper::supported_user_mapping_options_{};
}  // namespace foreign_storage
