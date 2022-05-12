/*
 * Copyright 2022 HEAVY.AI, Inc.
 */

#include "DistributedInsertConnector.h"
#include "Shared/misc.h"

namespace {
void convert_to_distributed_insert_data(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    Fragmenter_Namespace::InsertData& src_data,
    TInsertData& dst_data) {
  auto& cat = parent_session_info.getCatalog();
  dst_data.db_id = src_data.databaseId;
  dst_data.table_id = src_data.tableId;
  dst_data.num_rows = src_data.numRows;
  dst_data.column_ids = src_data.columnIds;
  dst_data.is_default = src_data.is_default;

  auto num_cols = dst_data.column_ids.size();

  for (size_t idx = 0; idx < num_cols; idx++) {
    auto columnId = dst_data.column_ids[idx];
    DataBlockPtr& src_block = src_data.data[idx];
    TDataBlockPtr& dst_block = dst_data.data.emplace_back();
    const ColumnDescriptor* cd = cat.getMetadataForColumn(dst_data.table_id, columnId);
    if (cd->columnType.is_geometry() ||
        (cd->columnType.is_string() &&
         cd->columnType.get_compression() == kENCODING_NONE)) {
      dst_block.__isset.var_len_data = true;
      for (auto& str : *src_block.stringsPtr) {
        TVarLen& varlen = dst_block.var_len_data.emplace_back();
        varlen.is_null = false;
        varlen.payload = str;
      }
    } else if (cd->columnType.is_array()) {
      dst_block.__isset.var_len_data = true;
      for (ArrayDatum& arrayDatum : *src_block.arraysPtr) {
        TVarLen& varlen = dst_block.var_len_data.emplace_back();
        if (arrayDatum.is_null) {
          varlen.is_null = true;
        } else {
          varlen.is_null = false;
          varlen.payload = std::string(reinterpret_cast<const char*>(arrayDatum.pointer),
                                       arrayDatum.length);
        }
      }
    } else {
      auto size = cd->columnType.get_logical_size();

      if (cd->columnType.is_string() &&
          cd->columnType.get_compression() == kENCODING_DICT) {
        size = cd->columnType.get_size();
      }

      int64_t data_rows = dst_data.is_default[idx] ? 1 : dst_data.num_rows;
      dst_block.__set_fixed_len_data(std::string(
          reinterpret_cast<const char*>(src_block.numbersPtr), data_rows * size));
    }
  }
}

void copy_insert_chunks_to_thrift(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const Fragmenter_Namespace::InsertChunks& insert_chunks,
    TInsertChunks& thrift_insert_chunks) {
  auto& cat = parent_session_info.getCatalog();
  auto columns =
      cat.getAllColumnMetadataForTable(insert_chunks.table_id, false, false, true);

  thrift_insert_chunks.table_id = insert_chunks.table_id;
  thrift_insert_chunks.db_id = insert_chunks.db_id;
  thrift_insert_chunks.valid_indices.resize(insert_chunks.valid_row_indices.size());
  std::copy(insert_chunks.valid_row_indices.begin(),
            insert_chunks.valid_row_indices.end(),
            thrift_insert_chunks.valid_indices.begin());
  thrift_insert_chunks.data.resize(columns.size());

  std::optional<size_t> num_rows;
  auto thrift_data_it = thrift_insert_chunks.data.begin();
  for (const auto col_desc : columns) {
    const auto& chunk = shared::get_from_map(insert_chunks.chunks, col_desc->columnId);
    auto data_buffer = chunk->getBuffer();
    CHECK(data_buffer);

    thrift_data_it->data_buffer.resize(data_buffer->size());
    data_buffer->read(reinterpret_cast<int8_t*>(thrift_data_it->data_buffer.data()),
                      data_buffer->size());
    thrift_data_it->__isset.data_buffer = true;

    CHECK(data_buffer->hasEncoder());
    const auto num_rows_in_data_buffer = data_buffer->getEncoder()->getNumElems();
    if (!num_rows.has_value()) {
      num_rows = num_rows_in_data_buffer;
    } else {
      CHECK_EQ(num_rows.value(), num_rows_in_data_buffer);
    }

    if (col_desc->columnType.is_varlen_indeed()) {
      auto index_buffer = chunk->getIndexBuf();
      CHECK(index_buffer);
      thrift_data_it->index_buffer.resize(index_buffer->size());
      index_buffer->read(reinterpret_cast<int8_t*>(thrift_data_it->index_buffer.data()),
                         index_buffer->size());
      thrift_data_it->__isset.index_buffer = true;
    }

    thrift_data_it++;
  }
  CHECK(num_rows.has_value());
  thrift_insert_chunks.num_rows = num_rows.value();
}

}  // namespace

namespace Fragmenter_Namespace {

void DistributedInsertConnector::insertChunksToLeaf(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const size_t leaf_idx,
    const Fragmenter_Namespace::InsertChunks& insert_chunks) {
  TInsertChunks thrift_insert_chunks;
  copy_insert_chunks_to_thrift(parent_session_info, insert_chunks, thrift_insert_chunks);

  const auto td =
      parent_session_info.getCatalog().getMetadataForTable(insert_chunks.table_id);

  if (table_is_replicated(td)) {
    int leaf_count = leaf_aggregator_->leafCount();
    for (int leaf = 0; leaf < leaf_count; leaf++) {
      leaf_aggregator_->insertChunksToLeaf(
          parent_session_info, leaf, thrift_insert_chunks);
    }
  } else {
    leaf_aggregator_->insertChunksToLeaf(
        parent_session_info, leaf_idx, thrift_insert_chunks);
  }
}

void DistributedInsertConnector::insertDataToLeaf(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    const size_t leaf_idx,
    InsertData& insert_data) {
  TInsertData dst_data;
  convert_to_distributed_insert_data(parent_session_info, insert_data, dst_data);

  const auto td =
      parent_session_info.getCatalog().getMetadataForTable(insert_data.tableId);

  if (table_is_replicated(td)) {
    // TODO(max): make it async and parallel
    int leaf_count = leaf_aggregator_->leafCount();
    for (int leaf = 0; leaf < leaf_count; leaf++) {
      leaf_aggregator_->insertDataToLeaf(parent_session_info, leaf, dst_data);
    }
  } else {
    leaf_aggregator_->insertDataToLeaf(parent_session_info, leaf_idx, dst_data);
  }
}

void DistributedInsertConnector::checkpoint(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    int table_id) {
  leaf_aggregator_->checkpointLeaves(parent_session_info, table_id);
}

void DistributedInsertConnector::rollback(
    const Catalog_Namespace::SessionInfo& parent_session_info,
    int table_id) {
  auto& catalog = parent_session_info.getCatalog();
  auto db_id = catalog.getDatabaseId();
  auto table_epochs =
      leaf_aggregator_->getLeafTableEpochs(parent_session_info, db_id, table_id);
  leaf_aggregator_->setLeafTableEpochs(parent_session_info, db_id, table_epochs);
}

}  // namespace Fragmenter_Namespace
