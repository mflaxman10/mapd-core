#pragma once

#include "QueryRenderer/Data/Transforms/Aggregate/thrust/ThrustOpInterface.h"

namespace QueryRenderer {

class TopBottomKOp;

class TopBottomKOpEvaluator : public ThrustDepOpEvaluator<TopBottomKOpEvaluator> {
 public:
  TopBottomKOpEvaluator(const TopBottomKOp* parent_xform_op);
  TopBottomKOpEvaluator(const TopBottomKOp* parent_xform_op,
                        const bool ascending,
                        const uint16_t k);
  ~TopBottomKOpEvaluator() final = default;

  OpType getOpType() const final;

  bool isAscending() const { return asc_; }
  uint16_t getK() const { return k_; }

 private:
  const bool asc_;
  const uint16_t k_;
};

}  // namespace QueryRenderer
