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

#include "OdbcDataWrapper.h"
#include "ForeignStorageException.h"
#include "Shared/misc.h"

#include "FsiJsonUtils.h"
namespace {

/*
 * Text data returned from the odbc layer is a block of fixed length strings, though
 * the strings themselves are null terminated.
 * For dictionary and non dictionary processing the data needs to be presented as a
 * vector of strings.
 * Note the 'accumulation' param strings does not need to be empty.
 */
void convert_block_to_vector_string(size_t num_of_strings,
                                    size_t str_size,
                                    const std::unique_ptr<int8_t[]>& data_buffer_ptr,
                                    std::vector<std::string>& strings) {
  size_t original_string_size = strings.size();
  strings.reserve(original_string_size + num_of_strings);
  // use a tmp variable to make subsequent commands simpler
  const char* text_block = reinterpret_cast<const char*>(data_buffer_ptr.get());

  for (size_t i = original_string_size; i < num_of_strings; i++) {
    strings.emplace_back(text_block + i * str_size, strlen(text_block + i * str_size));
  }
}

/*
 * Takes a vector of strings and if encoded runs them
 * through the dictionary process and add the results (numbers) to the chunk
 * or simply adds the strings themselves.
 */
void load_strings_into_chunk(const std::unique_ptr<int8_t[]>& data_buffer_ptr,
                             size_t num_elements,
                             size_t data_size,
                             bool is_dictionary_encoded,
                             const DictDescriptor* dict_descriptor,
                             Chunk_NS::Chunk& chunk) {
  std::vector<std::string> strings;
  convert_block_to_vector_string(num_elements, data_size, data_buffer_ptr, strings);
  // Note - DataBlockPtr will contain a raw ptr
  // to either the data in dest_ids or strings; when its
  // used in chunk append the relevant memory allocation
  // must still be in scope.
  DataBlockPtr data_block;
  std::vector<int32_t> dest_ids;
  if (is_dictionary_encoded) {
    // Encode strings and append encoded integers to chunk
    StringDictionary* string_dictionary = dict_descriptor->stringDict.get();
    dest_ids.resize(strings.size());
    string_dictionary->getOrAddBulk(strings, &dest_ids[0]);
    data_block.numbersPtr = reinterpret_cast<int8_t*>(&dest_ids[0]);
  } else {
    // Append string vector to chunk
    data_block.stringsPtr = const_cast<std::vector<std::string>*>(&strings);
  }
  chunk.appendData(data_block, strings.size(), 0);
}

void load_temporal_into_chunk(const std::unique_ptr<int8_t[]>& data_buffer_ptr,
                              size_t num_elements,
                              size_t data_size,
                              const SQLTypeInfo& sql_type_info,
                              Chunk_NS::Chunk& chunk) {
  std::vector<int64_t> ts;
  auto dptr = data_buffer_ptr.get();
  for (size_t i = 0; i < num_elements; i++) {
    size_t offset = i * data_size;
    int64_t epoch =
        foreign_storage::temporal_conversion_utility(dptr + offset, sql_type_info);
    ts.push_back(epoch);
  }
  DataBlockPtr ptr;
  ptr.numbersPtr = reinterpret_cast<int8_t*>(&ts[0]);
  chunk.appendData(ptr, ts.size(), 0);
}

void json_extract_column_descriptions(
    const rapidjson::Value& column_values,
    std::vector<foreign_storage::RemoteColumnDescription>& remote_column_detail) {
  auto array = column_values.GetArray();
  for (auto& cd : array) {
    foreign_storage::RemoteColumnDescription rcd;
    rcd.column_name = cd.FindMember("column_name")->value.GetString();
    rcd.data_size = cd.FindMember("data_size")->value.GetInt64();
    rcd.decimal_digits = cd.FindMember("decimal_digits")->value.GetInt64();
    rcd.omnisci_type = (SQLTypes)cd.FindMember("omnisci_type")->value.GetInt();
    rcd.omnisci_type_name = cd.FindMember("omnisci_type_name")->value.GetString();
    remote_column_detail.push_back(rcd);
  }
}

void json_add_column_descriptions(
    rapidjson::Document& document,
    const std::vector<foreign_storage::RemoteColumnDescription>& remote_column_detail) {
  // Add an array of column descriptions
  rapidjson::Value column_values(rapidjson::kArrayType);
  for (auto cd : remote_column_detail) {
    rapidjson::Value column_value(rapidjson::kObjectType);
    column_value.AddMember("column_name", cd.column_name, document.GetAllocator());
    column_value.AddMember("data_size", cd.data_size, document.GetAllocator());
    column_value.AddMember("decimal_digits", cd.decimal_digits, document.GetAllocator());
    column_value.AddMember("omnisci_type", cd.omnisci_type, document.GetAllocator());
    column_value.AddMember(
        "omnisci_type_name", cd.omnisci_type_name, document.GetAllocator());
    column_values.PushBack(column_value, document.GetAllocator());
  }
  document.AddMember("column_values", column_values, document.GetAllocator());
  return;
}

}  // namespace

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
  if ((options.find(ODBC_DSN_KEY) == options.end()) &&
      (options.find(ODBC_CONNECTION_KEY) == options.end())) {
    throw ForeignStorageException{
        "Foreign server options must contain a value for either \"" +
        std::string(ODBC_DSN_KEY) + "\" or \"" + std::string(ODBC_CONNECTION_KEY) +
        "\"."};
  }

  if ((options.find(ODBC_DSN_KEY) != options.end()) &&
      (options.find(ODBC_CONNECTION_KEY) != options.end())) {
    throw ForeignStorageException{"Foreign server options must contain only one of \"" +
                                  std::string(ODBC_DSN_KEY) + "\" or \"" +
                                  std::string(ODBC_CONNECTION_KEY) + "\"."};
  }
}

void OdbcDataWrapper::validateTableOptions(const ForeignTable* foreign_table) const {
  if (foreign_table->options.find(ODBC_SELECT_KEY) == foreign_table->options.end() ||
      foreign_table->options.find(ODBC_SELECT_KEY)->second.empty()) {
    throw ForeignStorageException{"Foreign table options must contain a value for \"" +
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

void OdbcDataWrapper::populateChunkMetadata(ChunkMetadataVector& chunk_metadata_vector) {
  // The ODBC data wrapper doesn't currently support refresh and therefore
  // populateChunkMetadata is only called prior to an initial load of any data.
  //
  // TODO examine error handling implications when implementing refresh

  auto catalog = Catalog_Namespace::SysCatalog::instance().getCatalog(db_id_);

  std::list<ColumnDescriptor const*> columns =
      catalog->getAllColumnMetadataForTableUnlocked(
          foreign_table_->tableId, false, false, true);

  std::unique_ptr<OdbcConnection> odbc_connection =
      OdbcConnection::create(getDbConnectionInfo());

  auto db_select = getDbSelect();
  CHECK(db_select) << "Error base foreign  select string not supplied. Required for "
                      "remote ODBC connection";

  odbc_connection->getRemoteColumnDetailsValidateRemoteMetaData(
      db_select.value(), columns, remote_column_details_);
  auto rec_cnt = odbc_connection->getRecordCnt(db_select.value());

  int number_fragments = (rec_cnt / foreign_table_->maxFragRows);
  int rows_remaining = rec_cnt - (foreign_table_->maxFragRows * number_fragments);

  // chunk_metadata_map keeps a copy of the metadata for use in populateChunkBuffers
  chunk_metadata_map_.clear();

  for (int frag_num = 0; frag_num <= number_fragments; frag_num++) {
    int num_elements_this_fragment =
        (frag_num == number_fragments) ? rows_remaining : foreign_table_->maxFragRows;
    fragment_remote_db_rownumber_start_[frag_num] =
        frag_num * foreign_table_->maxFragRows;

    for (auto column : columns) {
      ChunkKey chunk_key{db_id_, foreign_table_->tableId, column->columnId, frag_num};
      if (column->columnType.is_varlen_indeed()) {
        chunk_key.emplace_back(1);
      }
      ForeignStorageBuffer empty_buffer;
      empty_buffer.initEncoder(column->columnType);
      auto metadata = empty_buffer.getEncoder()->getMetadata(column->columnType);

      metadata->numElements = num_elements_this_fragment;
      metadata->numBytes = column->columnType.is_varlen_indeed()
                               ? 0
                               : metadata->numElements * column->columnType.get_size();
      chunk_metadata_vector.emplace_back(chunk_key, metadata);
      chunk_metadata_map_[chunk_key] = metadata;
    }
  }
}

std::unique_ptr<int8_t[]> OdbcDataWrapper::readRemoteDataSource(
    const ChunkKey& key,
    int64_t remote_starting_row,
    int32_t num_rows,
    SQLTypes sql_type) {
  /*
   * Having done all preparatory work, now connect to the remote db
   * and read a chunk of data from a column.
   *
   * TODO change to allow for a raw ptr to provided if the Abstractbuffer
   * used in the calling program supports direct writes.
   */
  auto remote_column_detail = remote_column_details_[key[CHUNK_KEY_COLUMN_IDX] - 1];

  std::unique_ptr<OdbcConnection> odbc_connection =
      OdbcConnection::create(getDbConnectionInfo());
  auto db_select = getDbSelect();

  auto data_buffer_ptr =
      std::make_unique<int8_t[]>(remote_column_detail.data_size * num_rows);
  odbc_connection->runSelectCmd(remote_starting_row,
                                num_rows,
                                db_select.value(),
                                remote_column_detail,
                                data_buffer_ptr.get());
  return data_buffer_ptr;
}

void OdbcDataWrapper::processChunkbuffer(
    const std::map<ChunkKey, AbstractBuffer*>& required_buffers,
    const ColumnDescriptor* column_descriptor,
    const ChunkKey& key) {
  CHECK(!is_varlen_index_key(key));
  auto data_buffer = required_buffers.at(key);
  CHECK_EQ(data_buffer->size(), 0U);
  CHECK_GE(key.size(), size_t(4))
      << "Invalid chunk key supplied [" << show_chunk(key) << "]";

  CHECK(column_descriptor) << "Null column descriptor returned for chunk key ["
                           << show_chunk(key) << "]";

  AbstractBuffer* index_buffer = nullptr;

  if (is_varlen_data_key(key)) {
    // make sure there is an empty index buffer in the required buffer map
    ChunkKey index_key = key;
    index_key[CHUNK_KEY_VARLEN_IDX] = 2;
    auto itr = required_buffers.find(index_key);
    CHECK(itr != required_buffers.end())
        << "Variable data block (key " << show_chunk(key)
        << ") supplied without matching index block (key " << show_chunk(index_key)
        << ")";
    index_buffer = itr->second;
    CHECK_EQ(index_buffer->size(), 0U);
  }

  auto metadata_itr = chunk_metadata_map_.find(key);
  CHECK(chunk_metadata_map_.end() != metadata_itr)
      << "Metadata key [" << show_chunk(key) << "] not found in meta data map";

  /* Create a chunk, allocate its buffers and set encoder */
  auto chunk = Chunk_NS::Chunk{column_descriptor};
  // if type is columnType.is_varlen_indeed() numBytes will be zero.
  data_buffer->reserve(metadata_itr->second->numBytes);
  chunk.setBuffer(data_buffer);

  chunk.setIndexBuffer(index_buffer);
  // Sets the correct encoder on data_buffer based on column_descriptor supplied
  // earlier.
  chunk.initEncoder();

  auto data_buffer_ptr = readRemoteDataSource(
      key,
      fragment_remote_db_rownumber_start_[key[CHUNK_KEY_FRAGMENT_IDX]],
      metadata_itr->second->numElements,
      column_descriptor->columnType.get_type());

  auto catalog = Catalog_Namespace::SysCatalog::instance().getCatalog(db_id_);

  if (column_descriptor->columnType.is_timestamp() ||
      column_descriptor->columnType.is_time() ||
      column_descriptor->columnType.is_date()) {
    load_temporal_into_chunk(
        data_buffer_ptr,
        metadata_itr->second->numElements,
        remote_column_details_[key[CHUNK_KEY_COLUMN_IDX] - 1].data_size,
        column_descriptor->columnType,
        chunk);
  } else if (column_descriptor->columnType.is_string()) {
    // TODO Validate use of DictUnlocked method
    load_strings_into_chunk(
        data_buffer_ptr,
        metadata_itr->second->numElements,
        remote_column_details_[key[CHUNK_KEY_COLUMN_IDX] - 1].data_size,
        column_descriptor->columnType.is_dict_encoded_string(),
        catalog->getMetadataForDictUnlocked(
            column_descriptor->columnType.get_comp_param(), true),
        chunk);
  } else {
    // Append raw data to chunk
    DataBlockPtr data_block;
    data_block.numbersPtr = data_buffer_ptr.get();
    chunk.appendData(data_block, metadata_itr->second->numElements, 0);
  }
  // Update cached metadata and fragmenter
  auto cached_metadata = chunk_metadata_map_[key];
  cached_metadata->numBytes = data_buffer->size();
  auto chunk_metadata =
      chunk.getBuffer()->getEncoder()->getMetadata(column_descriptor->columnType);
  cached_metadata->chunkStats.max = chunk_metadata->chunkStats.max;
  cached_metadata->chunkStats.min = chunk_metadata->chunkStats.min;
  cached_metadata->chunkStats.has_nulls = chunk_metadata->chunkStats.has_nulls;
  if (foreign_table_->fragmenter) {
    foreign_table_->fragmenter->updateColumnChunkMetadata(
        column_descriptor, key[CHUNK_KEY_FRAGMENT_IDX], cached_metadata);
  }
}

void OdbcDataWrapper::populateChunkBuffers(
    const std::map<ChunkKey, AbstractBuffer*>& required_buffers,
    const std::map<ChunkKey, AbstractBuffer*>& optional_buffers) {
  // Individual calls to populateChunkBuffer need only have
  // an entry for a single chunk,
  // If multiple entries are supplied they must all be for the same fragment.

  // TODO add code to update the metadata information min/max during populate.

  CHECK(!required_buffers.empty());
  if (0 != optional_buffers.size()) {
    throw ForeignStorageException(
        "OdbcDataWrapper - optional buffers not yet implemented");
  }
  auto catalog = Catalog_Namespace::SysCatalog::instance().getCatalog(db_id_);
  CHECK(catalog);

  for (auto [key, data_buffer] : required_buffers) {
    const ColumnDescriptor* column_descriptor = catalog->getMetadataForColumnUnlocked(
        key[CHUNK_KEY_TABLE_IDX], key[CHUNK_KEY_COLUMN_IDX]);
    CHECK(column_descriptor) << "Null column descriptor returned for chunk key ["
                             << show_chunk(key) << "]";
    if (!is_varlen_index_key(key)) {
      // index chunks are processed at the same time as the data chunk.
      processChunkbuffer(required_buffers, column_descriptor, key);
    }
  }
}

std::string OdbcDataWrapper::getSerializedDataWrapper() const {
  auto cached_metadata = chunk_metadata_map_;
  rapidjson::Document document;
  document.SetObject();
  json_utils::add_value_to_object(document,
                                  fragment_remote_db_rownumber_start_,
                                  "fragment_remote_db_rownumber_start_",
                                  document.GetAllocator());
  json_add_column_descriptions(document, remote_column_details_);
  auto string_doc = json_utils::write_to_string(document);
  LOG(INFO) << string_doc;
  return string_doc;
}

void OdbcDataWrapper::restoreDataWrapperInternals(
    const std::string& file_path,
    const ChunkMetadataVector& chunk_metadata) {
  auto document = json_utils::read_from_file(file_path);
  CHECK(document.IsObject());
  json_utils::get_value_from_object(document,
                                    fragment_remote_db_rownumber_start_,
                                    "fragment_remote_db_rownumber_start_");
  auto cds = document.FindMember("column_values");
  CHECK(cds != document.MemberEnd()) << "restoreDataWrapperInternals error in json "
                                        "format. 'column_values' key not found";
  CHECK(cds->value.IsArray()) << "Error in json format. 'column_values' wrong type "
                              << foreign_storage::json_utils::get_type_as_string(
                                     cds->value)
                              << " [" << cds->value.GetType() << "] found.";
  json_extract_column_descriptions(cds->value.GetArray(), remote_column_details_);

  std::copy(chunk_metadata.begin(),
            chunk_metadata.end(),
            std::inserter(chunk_metadata_map_, chunk_metadata_map_.begin()));

  is_restored_ = true;
}

bool OdbcDataWrapper::isRestored() const {
  return is_restored_;
}

OdbcConnectionInfo OdbcDataWrapper::getDbConnectionInfo() const {
  auto& server_options = foreign_table_->foreign_server->options;
  if (auto entry = server_options.find(ODBC_DSN_KEY); entry != server_options.end()) {
    return {entry->second, std::nullopt};
  } else {
    entry = server_options.find(ODBC_CONNECTION_KEY);
    CHECK(entry != server_options.end())
        << "Error db connection string not supplied.  Required for "
           "remote ODBC connection";
    return {std::nullopt, entry->second};
  }
}

std::optional<std::string> OdbcDataWrapper::getDbSelect() const {
  auto entry = foreign_table_->options.find(ODBC_SELECT_KEY);
  if (entry == foreign_table_->options.end()) {
    return {};
  }
  // To wrap the statement in limits etc any ';'
  // in the sql will get in the way and need to be removed.
  // At the moment the UI takes a const pointer to the foreign_table_
  // so it seemed best to do it here.
  static std::regex trailing_semicolon("\\s*;\\s*$");
  std::string query = std::regex_replace(entry->second, trailing_semicolon, "");
  return {query};
}

const std::set<std::string_view> OdbcDataWrapper::supported_table_options_{
    ODBC_SELECT_KEY};
const std::set<std::string_view> OdbcDataWrapper::supported_server_options_{
    ODBC_DSN_KEY,
    ODBC_CONNECTION_KEY};
const std::set<std::string_view> OdbcDataWrapper::supported_user_mapping_options_{};
}  // namespace foreign_storage
