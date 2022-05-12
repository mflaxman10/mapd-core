/*
 * Copyright 2022 HEAVY.AI, Inc.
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
            const size_t row_count,
            const Catalog_Namespace::SessionInfo* session_info) override;
  bool loadNoCheckpoint(
      const std::vector<std::unique_ptr<import_export::TypedImportBuffer>>&
          import_buffers,
      const size_t row_count,
      const Catalog_Namespace::SessionInfo* session_info) override;
  void checkpoint() override;
  void setTableEpochs(
      const std::vector<Catalog_Namespace::TableEpochInfo>& table_epochs) override;
  std::vector<Catalog_Namespace::TableEpochInfo> getTableEpochs() const override;
  LeafAggregator* getLeafAggregator();

 private:
  bool loadDistImpl(const std::vector<std::unique_ptr<import_export::TypedImportBuffer>>&
                        import_buffers,
                    const size_t row_count,
                    const Catalog_Namespace::SessionInfo* session_info);
  bool loadToShard(const std::vector<std::unique_ptr<import_export::TypedImportBuffer>>&
                       import_buffers,
                   const size_t row_count,
                   const size_t shard_idx,
                   const Catalog_Namespace::SessionInfo* session_info);

  const Catalog_Namespace::SessionInfo& parent_session_info_;
  LeafAggregator* aggregator_;
  std::atomic<uint64_t> load_call_count_;
};

#endif  // DISTRIBUTEDLOADER_H
