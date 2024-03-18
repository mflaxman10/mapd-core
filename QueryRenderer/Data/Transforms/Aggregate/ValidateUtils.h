#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/AggXformOp.h"

namespace QueryRenderer {

struct ValidateUtils {
  static void validateNumOrDictEncodedStrInput(const BaseDataTableShPtr& in_data,
                                               const LayoutAttrInfoSet& inputs,
                                               const AggOp* curr_op);
};

}  // namespace QueryRenderer
