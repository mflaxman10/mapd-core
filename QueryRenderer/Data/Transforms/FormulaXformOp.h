#ifndef QUERYRENDERER_FORMULAXFORMOP_H_
#define QUERYRENDERER_FORMULAXFORMOP_H_

#include "XformOp.h"
#include <muparserx/mpParser.h>

namespace QueryRenderer {

class FormulaOp : public XformDepOp {
 public:
  FormulaOp(const XformShPtr& prntXform, const std::string& formulaStr, const DepOpMap& dependencies);
  ~FormulaOp() {}
  OpType getOpType() const final { return OpType::FORMULA; }
  std::string getOpTypeAsStr() const final { return to_string(getOpType()) + " - \"" + _formulaStr + "\""; }
  DepOpInfoMap getRequiredDependencyInfo() const final;
  void setDependency(const XformOpShPtr& op) final;

 private:
  const std::string _formulaStr;
  DepOpMap _dependencies;
  DepOpDefsMap _depDefs;
  ::mup::ParserX _expParser;

  AnyDataType _evaluate(const BufferInfoMap& bufferInfo, const EvaluatedDepOpMap& dependencyResults) final;
  const DepOpMap* _getDependencyOps(const OpType* opType = nullptr) const final { return &_dependencies; }
  const DepOpDefsMap* _getDepOpDefsMap() const final { return &_depDefs; }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_FORMULAXFORMOP_H_
