/*
 * Copyright 2022 HEAVY.AI, Inc.
 */

#include "DistributedLoader.h"
#include "QueryEngine/ErrorHandling.h"
#include "QueryEngine/Execute.h"

#include <future>

DistributedLoader::DistributedLoader(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const TableDescriptor* t,
    LeafAggregator* aggregator)
    : Loader(parent_session_info.getCatalog(), t)
    , parent_session_info_(parent_session_info)
    , aggregator_(aggregator)
    , load_call_count_(rand() % 100) {
}  // Introduce a random start leaf so single loads don't all go to same leaf

// only called from bulk load
void DistributedLoader::checkpoint() {
  LOG(INFO) << "Executing checkpoint for distributed loader";

  if (getTableDesc()->persistenceLevel ==
      Data_Namespace::MemoryLevel::DISK_LEVEL) {  // only checkpoint disk-resident tables
    aggregator_->checkpointLeaves(parent_session_info_, getTableDesc()->tableId);
  }
}

LeafAggregator* DistributedLoader::getLeafAggregator() {
  return aggregator_;
}

// only called from bulk loader to rollback entire load
void DistributedLoader::setTableEpochs(
    const std::vector<Catalog_Namespace::TableEpochInfo>& table_epochs) {
  LOG(INFO) << "Executing setTableEpochs for distributed loader";
  aggregator_->setLeafTableEpochs(parent_session_info_,
                                  parent_session_info_.getCatalog().getCurrentDB().dbId,
                                  table_epochs);
}

// only called from bulk loader to rollback entire load
std::vector<Catalog_Namespace::TableEpochInfo> DistributedLoader::getTableEpochs() const {
  LOG(INFO) << "Executing getTableEpochs for distributed loader";
  return aggregator_->getLeafTableEpochs(
      parent_session_info_,
      parent_session_info_.getCatalog().getCurrentDB().dbId,
      getTableDesc()->tableId);
}

bool DistributedLoader::load(
    const std::vector<std::unique_ptr<import_export::TypedImportBuffer>>& import_buffers,
    const size_t row_count,
    const Catalog_Namespace::SessionInfo* session_info) {
  bool ret = loadDistImpl(import_buffers, row_count, session_info);
  checkpoint();
  return ret;
}

bool DistributedLoader::loadNoCheckpoint(
    const std::vector<std::unique_ptr<import_export::TypedImportBuffer>>& import_buffers,
    const size_t row_count,
    const Catalog_Namespace::SessionInfo* session_info) {
  return loadDistImpl(import_buffers, row_count, session_info);
}

bool DistributedLoader::loadDistImpl(
    const std::vector<std::unique_ptr<import_export::TypedImportBuffer>>& import_buffers,
    const size_t row_count,
    const Catalog_Namespace::SessionInfo* session_info) {
  if (table_desc_->nShards) {
    std::vector<OneShardBuffers> all_shard_import_buffers;
    std::vector<size_t> all_shard_row_counts;
    const auto total_shard_count = table_desc_->nShards * aggregator_->leafCount();
    distributeToShards(all_shard_import_buffers,
                       all_shard_row_counts,
                       import_buffers,
                       row_count,
                       total_shard_count,
                       session_info);
    std::vector<std::future<bool>> leaf_load_tasks;
    bool success = true;
    for (size_t shard_idx = 0; shard_idx < total_shard_count; ++shard_idx) {
      if (!all_shard_row_counts[shard_idx]) {
        continue;
      }
      leaf_load_tasks.push_back(std::async(std::launch::async,
                                           [this,
                                            &all_shard_import_buffers,
                                            &all_shard_row_counts,
                                            shard_idx,
                                            session_info]() {
                                             return loadToShard(
                                                 all_shard_import_buffers[shard_idx],
                                                 all_shard_row_counts[shard_idx],
                                                 shard_idx,
                                                 session_info);
                                           }));
    }
    for (auto& leaf_load_task : leaf_load_tasks) {
      success = success && leaf_load_task.get();
    }
    return success;
  }
  return loadToShard(import_buffers, row_count, 0, session_info);
}

// TODO we should call the string dictionay encoding in an async manner same as we do for
// local loads
bool DistributedLoader::loadToShard(
    const std::vector<std::unique_ptr<import_export::TypedImportBuffer>>& import_buffers,
    const size_t row_count,
    const size_t shard_idx,
    const Catalog_Namespace::SessionInfo* session_info) {
  const auto shard_tables = catalog_.getPhysicalTablesDescriptors(table_desc_);
  const auto shards_per_leaf = table_desc_->nShards;
  const auto shard_leaf_idx = shards_per_leaf ? shard_idx / shards_per_leaf : 0;
  TInsertData thrift_insert_data;
  thrift_insert_data.db_id = insert_data_.databaseId;
  thrift_insert_data.table_id = shards_per_leaf
                                    ? shard_tables[shard_idx % shards_per_leaf]->tableId
                                    : insert_data_.tableId;
  thrift_insert_data.column_ids = insert_data_.columnIds;
  thrift_insert_data.num_rows = row_count;
  thrift_insert_data.is_default = insert_data_.is_default;
  for (const auto& import_buff : import_buffers) {
    TDataBlockPtr p;
    if (import_buff->getTypeInfo().is_number() || import_buff->getTypeInfo().is_time() ||
        import_buff->getTypeInfo().get_type() == kBOOLEAN) {
      const auto ptr = reinterpret_cast<const char*>(import_buff->getAsBytes());
      const auto size = import_buff->getElementSize() * row_count;
      p.__set_fixed_len_data(std::string(ptr, size));
    } else if (import_buff->getTypeInfo().is_string()) {
      auto string_payload_ptr = import_buff->getStringBuffer();
      CHECK_EQ(row_count, string_payload_ptr->size());
      if (import_buff->getTypeInfo().get_compression() == kENCODING_NONE) {
        for (const auto& str : *string_payload_ptr) {
          TVarLen varlen_str;
          varlen_str.payload = str;
          varlen_str.is_null = false;
          p.__isset.var_len_data = true;
          p.var_len_data.push_back(varlen_str);
        }
      } else {
        CHECK_EQ(kENCODING_DICT, import_buff->getTypeInfo().get_compression());
        import_buff->addDictEncodedString(*string_payload_ptr);
        const auto ptr =
            reinterpret_cast<const char*>(import_buff->getStringDictBuffer());
        const auto size = import_buff->getTypeInfo().get_size() * row_count;
        p.__set_fixed_len_data(std::string(ptr, size));
      }
    } else if (import_buff->getTypeInfo().is_geometry()) {
      auto geo_payload_ptr = import_buff->getGeoStringBuffer();
      for (const auto& str : *geo_payload_ptr) {
        TVarLen varlen_str;
        varlen_str.payload = str;
        varlen_str.is_null = false;
        p.__isset.var_len_data = true;
        p.var_len_data.push_back(varlen_str);
      }
    } else {
      CHECK(import_buff->getTypeInfo().get_type() == kARRAY);
      std::vector<ArrayDatum>* arrays_ptr{nullptr};
      if (IS_STRING(import_buff->getTypeInfo().get_subtype())) {
        CHECK(import_buff->getTypeInfo().get_compression() == kENCODING_DICT);
        import_buff->addDictEncodedStringArray(*import_buff->getStringArrayBuffer());
        arrays_ptr = import_buff->getStringArrayDictBuffer();
      } else {
        arrays_ptr = import_buff->getArrayBuffer();
      }
      for (const auto& arr_datum : *arrays_ptr) {
        TVarLen t_arr_datum;
        if (arr_datum.is_null) {
          t_arr_datum.is_null = true;
        } else {
          CHECK(arr_datum.pointer);
          t_arr_datum.payload = std::string(
              reinterpret_cast<const char*>(arr_datum.pointer), arr_datum.length);
          t_arr_datum.is_null = false;
        }
        p.__isset.var_len_data = true;
        p.var_len_data.push_back(t_arr_datum);
      }
    }
    thrift_insert_data.data.push_back(p);
  }
  if (table_desc_->partitions == "REPLICATED") {
    for (size_t leaf_idx = 0; leaf_idx < aggregator_->leafCount(); ++leaf_idx) {
      try {
        aggregator_->insertDataToLeaf(parent_session_info_, leaf_idx, thrift_insert_data);
      } catch (const std::exception& e) {
        LOG(ERROR) << "DistributedLoader Insert Exception: " << e.what();
        return false;
      }
    }
    return true;
  }
  const auto old_call_count = load_call_count_.fetch_add(1);
  const size_t leaf_idx =
      shards_per_leaf ? shard_leaf_idx : old_call_count % aggregator_->leafCount();
  try {
    aggregator_->insertDataToLeaf(parent_session_info_, leaf_idx, thrift_insert_data);
  } catch (const std::exception& e) {
    LOG(ERROR) << "DistributedLoader for parent session "
               << parent_session_info_.get_session_id()
               << " Insert Exception: " << e.what();
    return false;
  }
  return true;
}
