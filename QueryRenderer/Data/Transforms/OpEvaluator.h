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

  const AggDataList& getResults() const;

  /**
   * Merges results from different sources and applies the merge to the op.
   * This is called in two cases, to merge results from leaves on the aggregator in
   * distributed, and to merge results from multi-gpus in an instance.
   *
   * Vector of results is taken as an r-value (std::moved) as the op will
   * take ownership of the results after they've been merged
   */
  virtual void mergeAndApplyResults(std::vector<AggDataList>&& evaluator_results);

#ifndef __CUDACC__
  // if we're doing an nvcc build, avoid the thrift types
  static std::vector<TRenderDatum> mergeDistributedRenderStepOp(
      const std::string& evaluator_name,
      const std::string& data_table_name,
      const std::string& attr_name,
      const std::string& op_type,
      const std::vector<TRenderStepResult>& leaf_render_steps_data);
#endif  // __CUDACC__

  virtual void mergeResults(const AggDataList& result);
  virtual OpType getOpType() const = 0;

  void initWithCopyOfResults(AggDataList results);
  void takeOwnershipOfResults(AggDataList&& results);

 protected:
  OpEvaluator(const XformOp* parent_xform_op);

  // Called after results have been set on the instance, so it validates the contents
  // of the `results_` member below.
  virtual void validateResults() const {}

  AggDataList results_;
  const XformOp*
      parent_xform_op_;  // currently unused, but could be useful at some point, so it's
                         // available. Do note that this can be a nullptr as an
                         // OpEvaluator can be created when merging distributed results in
                         // the aggregator, in which case a parent_xform_op is not defined
};

}  // namespace QueryRenderer
