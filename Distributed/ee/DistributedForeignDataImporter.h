/*
 * Copyright 2022 HEAVY.AI, Inc.
 */

#pragma once

#include "Catalog/TableDescriptor.h"
#include "ImportExport/AbstractImporter.h"
#include "ImportExport/CopyParams.h"
#include "ParserNode.h"

#include "ImportExport/ForeignDataImporter.h"

namespace distributed {

#ifdef MAPD_EDITION_EE
class DistributedForeignDataImporter : public import_export::ForeignDataImporter {
 public:
  DistributedForeignDataImporter(const std::string& file_path,
                                 const import_export::CopyParams& copy_params,
                                 const TableDescriptor* table,
                                 LeafAggregator* leaf_aggregator);

  /*
   * Get the leaf aggregator. Only necessarily supported in distributed mode.
   */
  LeafAggregator* getLeafAggregator() override;

 private:
  LeafAggregator* leaf_aggregator_;
};
#endif
}  // namespace distributed
