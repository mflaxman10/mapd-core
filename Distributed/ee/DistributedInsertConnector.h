/*
 * Copyright 2022 HeavyAI, Inc.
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
