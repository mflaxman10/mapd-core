#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/AggXform.h"
#include "QueryRenderer/Data/Transforms/BaseXform.h"

namespace QueryRenderer {

class FormulaXform : public BaseXform {
 public:
  explicit FormulaXform(const QueryRendererContext& ctx, const QueryDataTableShPtr& data);
  ~FormulaXform() override {}

  bool hasData() const final { return true; }
  int numRows(const GpuId gpu_id) final { return 1; }

  XformType getXformType() const final { return XformType::kFormula; }
  bool hasOutput(const std::string& output) const final;
  const XformOpShPtr getOutputOp(const std::string& output) const final;
  std::set<std::string> getAllOutputNames() const final;

 private:
  void initialize(const XformShPtr& ptr, const JSONLocation& obj_loc) final;
  void initFromJSONObj(const XformShPtr& ptr, const JSONLocation& obj_loc);
  void markAggOpsDirtyAfterRenderStepInternal(const std::string& evaluator_name) final {}

  XformOpShPtr my_op_;
  std::string my_output_;

  friend XformShPtr createTransform(const QueryRendererContext&,
                                    const QueryDataTableShPtr&,
                                    const JSONLocation&);
};

}  // namespace QueryRenderer
