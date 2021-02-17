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

#include "S3SelectDataWrapper.h"

#include <queue>

#include <boost/filesystem.hpp>

#include "DataMgr/ForeignStorage/CsvShared.h"
#include "DataMgr/ForeignStorage/ForeignStorageException.h"
#include "DataMgr/ForeignStorage/ForeignTableSchema.h"
#include "DataMgr/ForeignStorage/FsiJsonUtils.h"
#include "DataMgr/ForeignStorage/ee/S3Utils.h"
#include "ImportExport/CopyParams.h"

namespace foreign_storage {
S3SelectDataWrapper::S3SelectDataWrapper() : db_id_(-1), foreign_table_(nullptr) {}

S3SelectDataWrapper::S3SelectDataWrapper(const int db_id,
                                         const ForeignTable* foreign_table)
    : db_id_(db_id), foreign_table_(foreign_table), is_restored_(false) {}

void S3SelectDataWrapper::validateTableOptions(const ForeignTable* foreign_table) const {
  AbstractFileStorageDataWrapper::validateTableOptions(foreign_table);
  foreign_storage::Csv::validate_options(foreign_table);
}

const std::set<std::string_view>& S3SelectDataWrapper::getSupportedTableOptions() const {
  return CsvDataWrapper{}.getSupportedTableOptions();
}

void S3SelectDataWrapper::populateChunkBuffers(
    std::map<ChunkKey, AbstractBuffer*>& required_buffers,
    std::map<ChunkKey, AbstractBuffer*>& optional_buffers) {
  throw ForeignStorageException{"Accessing data using S3_SELECT not yet supported"};
}

namespace {
// Create metadata for unscanned columns
// Any fragments with any updated rows between start_row and num_rows will be updated
// Chunks prior to start_row will be restored from  (ie for append
// workflows)
void add_placeholder_metadata(
    const ColumnDescriptor* column,
    const ForeignTable* foreign_table,
    const int db_id,
    const std::vector<size_t>& fragment_sizes,
    std::map<ChunkKey, std::shared_ptr<ChunkMetadata>>& chunk_metadata_map) {
  ChunkKey chunk_key = {db_id, foreign_table->tableId, column->columnId, 0};
  // Handle varlen column
  if (column->columnType.is_varlen_indeed()) {
    chunk_key.emplace_back(1);
  }
  // Create default metadata for each fragment
  for (size_t fragment_id = 0; fragment_id < fragment_sizes.size(); fragment_id++) {
    size_t num_elements = fragment_sizes[fragment_id];
    ForeignStorageBuffer empty_buffer;
    // Use default encoder metadata as in parquet wrapper
    empty_buffer.initEncoder(column->columnType);
    auto chunk_metadata = empty_buffer.getEncoder()->getMetadata(column->columnType);
    chunk_metadata->numElements = num_elements;
    chunk_key[CHUNK_KEY_FRAGMENT_IDX] = fragment_id;
    chunk_metadata_map[chunk_key] = chunk_metadata;
  }
}

// Construct range_size or smaller scan ranges between start and end
void add_scan_ranges(size_t start,
                     size_t end,
                     size_t range_size,
                     std::vector<S3ScanRange>& result) {
  size_t partition_start = start;
  while (partition_start <= end) {
    size_t partition_end = partition_start + range_size - 1;
    if (partition_end > end) {
      partition_end = end;
    }
    result.emplace_back(S3ScanRange({partition_start, partition_end}));
    partition_start = partition_end + 1;
  }
}

// Split S3ScanRange into num_parts and add to result
void divide_scan_range(const S3ScanRange& range,
                       int num_parts,
                       std::vector<S3ScanRange>& result) {
  size_t partition_size = std::ceil(((range->second - range->first) / num_parts));
  add_scan_ranges(range->first, range->second, partition_size, result);
}
}  // namespace

/**
 * Populates provided chunk metadata vector with metadata for table specified in given
 * chunk key.
 *
 * @param chunk_metadata_vector - vector to be populated with chunk metadata
 */
void S3SelectDataWrapper::populateChunkMetadata(
    ChunkMetadataVector& chunk_metadata_vector) {
  auto timer = DEBUG_TIMER(__func__);

  const auto copy_params = Csv::validate_and_get_copy_params(foreign_table_);
  auto catalog = Catalog_Namespace::SysCatalog::instance().getCatalog(db_id_);
  CHECK(catalog);

  auto user_mapping =
      catalog->getUserMapping(OMNISCI_ROOT_USER_ID, foreign_table_->foreign_server->id);
  if (user_mapping == nullptr) {
    // S3 select requires a valid user mapping
    throw ForeignStorageException{"S3_SELECT access requires a valid User Mapping."};
  }
  auto reduced_file_path =
      foreign_table_->getOption(AbstractFileStorageDataWrapper::FILE_PATH_KEY);

  select_client_ = std::make_unique<S3SelectClient>(
      (reduced_file_path ? *reduced_file_path : ""),
      foreign_table_->foreign_server,
      get_credentials(user_mapping),
      copy_params.has_header != import_export::ImportHeaderRow::NO_HEADER);

  // split file into region and count rows to find size of each fragment
  mapFileRegions(copy_params.buffer_size);

  for (auto& [chunk_key, chunk_metadata] : chunk_metadata_map_) {
    chunk_metadata_vector.emplace_back(chunk_key, chunk_metadata);
  }
}

/**
 * Scan the file set, breaking each file into subregions
 * Populate the fragment_id_to_file_regions_map_ with each region
 * Populate the chunk_metadata_map_ with default metadata
 * @param partition_size - default size of regions to partition files into
 */
void S3SelectDataWrapper::mapFileRegions(int partition_size) {
  num_rows_ = 0;
  fragment_id_to_file_regions_map_.clear();
  auto catalog = Catalog_Namespace::SysCatalog::instance().getCatalog(db_id_);
  CHECK(catalog);
  std::vector<S3ScanRange> ranges;
  size_t file_size = select_client_->getSize();

  // Make an initial partitioning of the file
  add_scan_ranges(0, file_size, partition_size, ranges);

  std::map<S3ScanRange, size_t> range_row_counts;
  // Some ranges may need so be split, so multiple passes may be needed
  while (ranges.size()) {
    auto row_counts = select_client_->getNumRows(ranges);

    // Keep track of regions too big to fit in a fragment
    std::vector<S3ScanRange> split_ranges;
    // Iterate over row counts adding them to split_ranges if too big
    for (size_t i = 0; i < ranges.size(); i++) {
      auto row_count = row_counts[i];
      if (row_count > foreign_table_->maxFragRows) {
        // Too many rows to fit into a single frament
        // Split into parts and add to split_ranges
        // Multiply for 1.5 for margin of error to reduce iterations
        int num_parts = std::ceil((1.5 * row_count) / foreign_table_->maxFragRows);
        // Need to split into at least 2 parts
        CHECK(num_parts > 1);
        divide_scan_range(ranges[i], num_parts, split_ranges);
      } else {
        // Add to map ordered by ranges
        range_row_counts[ranges[i]] = row_count;
      }
    }
    // Next iteration will rescan ranges that were too big
    ranges = std::move(split_ranges);
  }

  size_t fragment_row_count = 0;
  int frag_id = 0;
  std::vector<size_t> fragment_row_counts;
  // Add ranges to framgment map
  for (const auto& [range, row_count] : range_row_counts) {
    if (static_cast<int>(row_count + fragment_row_count) > foreign_table_->maxFragRows) {
      fragment_row_counts.push_back(fragment_row_count);
      fragment_row_count = row_count;
      frag_id++;
    } else {
      fragment_row_count += row_count;
    }
    fragment_id_to_file_regions_map_[frag_id].emplace_back(
        FileRegion("",
                   range->first,                    // start offset
                   fragment_row_count - row_count,  // first row
                   row_count,                       // num rows
                   range->second - range->first));  // num bytes
    num_rows_ += row_count;
  }

  // Add final fragments
  fragment_row_counts.push_back(fragment_row_count);

  // Create placeholder metadata
  auto columns = catalog->getAllColumnMetadataForTableUnlocked(
      foreign_table_->tableId, false, false, true);
  for (auto column : columns) {
    add_placeholder_metadata(
        column, foreign_table_, db_id_, fragment_row_counts, chunk_metadata_map_);
  }
}

void S3SelectDataWrapper::serializeDataWrapperInternals(
    const std::string& file_path) const {}

void S3SelectDataWrapper::restoreDataWrapperInternals(
    const std::string& file_path,
    const ChunkMetadataVector& chunk_metadata) {
  is_restored_ = true;
}

bool S3SelectDataWrapper::isRestored() const {
  return is_restored_;
}

}  // namespace foreign_storage
