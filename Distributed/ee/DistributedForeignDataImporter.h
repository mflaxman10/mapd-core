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
