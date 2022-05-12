/*
 * Copyright 2022 HEAVY.AI, Inc.
 */

#include "DistributedForeignDataImporter.h"

#ifdef MAPD_EDITION_EE
std::unique_ptr<Fragmenter_Namespace::InsertDataLoader::InsertConnector>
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
