/*
 * Copyright 2022 HEAVY.AI, Inc.
 */

#pragma once

#include "Fragmenter/InsertDataLoader.h"
#include "LeafAggregator.h"

namespace Fragmenter_Namespace {
class DistributedInsertConnector : public InsertDataLoader::InsertConnector {
 public:
  DistributedInsertConnector(LeafAggregator* aggregator) : leaf_aggregator_(aggregator) {}

  size_t leafCount() override { return leaf_aggregator_->leafCount(); }

  void insertChunksToLeaf(
      const Catalog_Namespace::SessionInfo& parent_session_info,
      const size_t leaf_idx,
      const Fragmenter_Namespace::InsertChunks& insert_chunks) override;

  void insertDataToLeaf(const Catalog_Namespace::SessionInfo& parent_session_info,
                        const size_t leaf_idx,
                        InsertData& insert_data) override;

  void checkpoint(const Catalog_Namespace::SessionInfo& parent_session_info,
                  int table_id) override;

  void rollback(const Catalog_Namespace::SessionInfo& parent_session_info,
                int table_id) override;

 protected:
  LeafAggregator* leaf_aggregator_;
};
}  // namespace Fragmenter_Namespace
