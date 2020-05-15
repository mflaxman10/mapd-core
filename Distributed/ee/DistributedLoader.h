/*
 * Copyright 2017 MapD Technologies, Inc.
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

#ifndef DISTRIBUTEDLOADER_H
#define DISTRIBUTEDLOADER_H

#include "ImportExport/Importer.h"
#include "LeafAggregator.h"

#include <atomic>
#include <mutex>
#include <unordered_set>

class DistributedLoader : public import_export::Loader {
 public:
  DistributedLoader(const Catalog_Namespace::SessionInfo& parent_session_info,
                    const TableDescriptor* t,
                    LeafAggregator* aggregator);

  bool load(const std::vector<std::unique_ptr<import_export::TypedImportBuffer>>&
                import_buffers,
            const size_t row_count) override;
  bool loadNoCheckpoint(
      const std::vector<std::unique_ptr<import_export::TypedImportBuffer>>&
          import_buffers,
      const size_t row_count,
      const Importer_NS::FileScanMetadata* file_scan_metadata =
          nullptr) override;

  void checkpoint() override;
  void setTableEpoch(const int32_t start_epoch) override;
  int32_t getTableEpoch() override;

 private:
  bool loadDistImpl(const std::vector<std::unique_ptr<import_export::TypedImportBuffer>>&
                        import_buffers,
                    const size_t row_count);
  bool loadToShard(const std::vector<std::unique_ptr<import_export::TypedImportBuffer>>&
                       import_buffers,
                   const size_t row_count,
                   const size_t shard_idx);

  const Catalog_Namespace::SessionInfo& parent_session_info_;
  LeafAggregator* aggregator_;
  std::atomic<uint64_t> load_call_count_;
};

#endif  // DISTRIBUTEDLOADER_H
