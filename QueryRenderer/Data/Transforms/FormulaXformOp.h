#ifndef QUERYRENDERER_FORMULAXFORMOP_H_
#define QUERYRENDERER_FORMULAXFORMOP_H_

#include "XformOp.h"

namespace QueryRenderer {

class FormulaXformOp : public XformDepOp {
 public:
  FormulaXformOp(const XformShPtr& prntXform, const std::string& formulaStr, const DepOpMap& dependencies);
  ~FormulaXformOp() {}
  OpType getOpType() const final { return OpType::FORMULA; }
  SQLTypeInfo getOutputType() const final;
  ::Rendering::GL::Resources::GLBufferAttrType getOutputGLType() const final;
  std::string getOpTypeAsStr() const final { return to_string(getOpType()) + " - \"" + _formulaStr + "\""; }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

  class Evaluator : public OpEvaluator {
   public:
    static OpEvaluatorShPtr create(const XformOp::EvaluatedDepOpMap& dependencyResults, const std::string& formulaStr);

   protected:
    Evaluator() : OpEvaluator() {}
  };

 private:
  const std::string _formulaStr;
  DepOpMap _dependencies;
  DepOpDefsMap _depDefs;
  mutable ::Rendering::GL::Resources::GLBufferAttrType _cachedOutputType;

  const XformOp::EvalResult _evaluate(const std::string& evaluatorName,
                                      CudaMappedBuffers* mappedBuffers,
                                      const EvaluatedDepOpMap& dependencyResults) final;
  const DepOpMap* _getDependencyOps(const OpType* opType = nullptr) const final { return &_dependencies; }
  const DepOpDefsMap* _getDepOpDefsMap() const final { return &_depDefs; }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_FORMULAXFORMOP_H_
