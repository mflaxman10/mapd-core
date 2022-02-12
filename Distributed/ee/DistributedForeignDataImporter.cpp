/*
 * Copyright 2021 OmniSci, Inc.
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

#include "DistributedForeignDataImporter.h"

#ifdef MAPD_EDITION_EE
std::unique_ptr<Fragmenter_Namespace::InsertDataLoader::DistributedConnector>
create_distributed_insert_connector(LeafAggregator* leaf_aggregator);
#endif

namespace distributed {

#ifdef MAPD_EDITION_EE
DistributedForeignDataImporter::DistributedForeignDataImporter(
    const std::string& file_path,
    const import_export::CopyParams& copy_params,
    const TableDescriptor* table,
    LeafAggregator* leaf_aggregator)
    : ForeignDataImporter(file_path, copy_params, table)
    , leaf_aggregator_(leaf_aggregator) {
  connector_ = create_distributed_insert_connector(leaf_aggregator_);
}

LeafAggregator* DistributedForeignDataImporter::getLeafAggregator() {
  return leaf_aggregator_;
}
#endif

}  // namespace distributed
