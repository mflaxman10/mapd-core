#pragma once

#include "QueryRenderer/Data/Transforms/Enums.h"
#include "QueryRenderer/Data/Transforms/Types.h"
#include "QueryRenderer/Interface/AggDataTypes.h"
#include "QueryRenderer/Interop/LayoutAttrInfo.h"

#ifndef __CUDACC__
// if we're doing an nvcc build, avoid the thrift types
#include "gen-cpp/heavy_types.h"
#endif  // __CUDACC__

namespace QueryRenderer {

class OpEvaluator {
 public:
  virtual ~OpEvaluator() = default;

  virtual OpType getOpType() const = 0;

 protected:
  OpEvaluator(const XformOp* parent_xform_op);

  const XformOp*
      parent_xform_op_;  // currently unused, but could be useful at some point, so it's
                         // available. Do note that this can be a nullptr as an
                         // OpEvaluator can be created when merging distributed results in
                         // the aggregator, in which case a parent_xform_op is not defined
};

}  // namespace QueryRenderer
