#pragma once

#include "QueryRenderer/Data/Transforms/XformOp.h"

namespace QueryRenderer {

class AggOp : public XformOp {
 public:
  using VisitedInputsSetShPtr = std::shared_ptr<std::unordered_set<std::string>>;

  ~AggOp() override = default;

  SQLTypeInfo getOutputType() const override;
  gfx::BufferAttrType getOutputBufferAttrType() const override;

  // extracts the input attr name for aggregator ops.
  // The should all only have 1 input.
  // Primarily used as an accessor for
  struct AggInputNameExtractor {
    using result_type = std::string;

    result_type operator()(const XformOpShPtr& xform_op) {
      CHECK(xform_op);
      auto const& inputs = xform_op->getInputs();
      CHECK_EQ(inputs.size(), 1u);
      return inputs.begin()->attr_name;
    }
  };

  LayoutAttrInfo getInputInfo() const {
    CHECK_EQ(inputs_.size(), 1u);
    return *(inputs_.begin());
  }

  std::string getInputAttrName() const {
    CHECK_EQ(inputs_.size(), 1u);
    return inputs_.begin()->attr_name;
  }

 protected:
  AggOp(const XformShPtr& parent_xform,
        const LayoutAttrInfo& input_info,
        const VisitedInputsSetShPtr& visited_inputs,
        const bool is_vector_op)
      : XformOp(parent_xform, input_info, is_vector_op)
      , visited_inputs_{visited_inputs} {}

  void validateInputBuffers();

  mutable VisitedInputsSetShPtr visited_inputs_;
};

class AggDepOp : public AggOp {
 public:
  ~AggDepOp() override = default;
  bool isDependentOp() const final { return true; }

 protected:
  AggDepOp(const XformShPtr& parent_xform,
           const LayoutAttrInfo& input_info,
           const VisitedInputsSetShPtr& visited_inputs,
           const bool is_vector_op)
      : AggOp(parent_xform, input_info, visited_inputs, is_vector_op) {}

  static XformOp::DepOpInfoMap generateInputDependencyInfo(
      const XformOp* op,
      const XformOp::DepOpDefsMap& dep_outputs);

  static void setInputDependency(XformOp* this_op,
                                 const XformOp::DepOpDefsMap& dep_outputs,
                                 XformOp::DepOpMap& dependent_ops_map,
                                 const XformOpShPtr& dep_op);

  mutable DepOpMap dependent_ops_;
};

}  // namespace QueryRenderer
