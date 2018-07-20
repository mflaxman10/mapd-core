#ifndef QUERYRENDERER_FORMULAXFORM_H_
#define QUERYRENDERER_FORMULAXFORM_H_

#include "AggXform.h"
#include "BaseXform.h"

namespace QueryRenderer {

class FormulaXform : public BaseXform {
 public:
  ~FormulaXform() {}

  bool hasData() const final { return true; }
  int numRows(const GpuId& gpuId) final { return 1; }

  XformType getXformType() const final { return XformType::FORMULA; }
  bool hasOutput(const std::string& output) const final;
  const XformOpShPtr getOutputOp(const std::string& output) const final;
  std::set<std::string> getAllOutputNames() const final;
  operator std::string() const final;

 private:
  FormulaXform(const QueryRendererContextShPtr& ctx, const QueryDataTableShPtr& dataPtr);

  void _initialize(const XformShPtr& ptr,
                   const rapidjson::Value& obj,
                   const rapidjson::Pointer& objPath) final;
  void _initFromJSONObj(const XformShPtr& ptr,
                        const rapidjson::Value& obj,
                        const rapidjson::Pointer& objPath);
  void _markAggOpsDirtyAfterRenderStepInternal(const std::string& evaluatorName) final {}

  XformOpShPtr _myop;
  std::string _myoutput;

  friend XformShPtr createTransform(const QueryRendererContextShPtr&,
                                    const QueryDataTableShPtr&,
                                    const rapidjson::Value&,
                                    const rapidjson::Pointer&);
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_FORMULAXFORM_H_
