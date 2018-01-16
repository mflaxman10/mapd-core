#ifndef QUERYRENDERER_FORMULAXFORM_H_
#define QUERYRENDERER_FORMULAXFORM_H_

#include "BaseXform.h"
#include "AggXform.h"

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

  template <typename T, typename std::enable_if<std::is_arithmetic<T>::value>::type* = nullptr>
  std::vector<T> getTypedVectorData(const std::string& evaluatorName, const std::vector<std::string>& attrs) const {
    std::vector<T> rtnvals;
    CHECK(_dataPtr);
    CHECK(dynamic_cast<AggXform*>(_dataPtr.get()) || dynamic_cast<FormulaXform*>(_dataPtr.get()));

    XformOp::CudaMappedBuffers mappedBuffers(_ctx->getCudaMgr(), _ctx->getRootGpuCache().get());
    std::transform(attrs.begin(),
                   attrs.end(),
                   std::back_inserter(rtnvals),
                   [this, &evaluatorName, &mappedBuffers](const std::string& attr) {
                     RUNTIME_EX_ASSERT(hasOutput(attr),
                                       std::string(*this) + ": Cannot evaluate operator for output \"" + attr +
                                           "\". The output does not exist.");

                     auto opPtr = getOutputOp(attr);
                     auto evalResult = opPtr->evaluate<T>(evaluatorName, &mappedBuffers);
                     LOG_IF(INFO, evalResult.eval_finished) << "Leaf evaluation for formula transform output \"" << attr
                                                            << "\" will be completed on the aggregator.";
                     return evalResult.value;
                   });

    return rtnvals;
  }

 private:
  FormulaXform(const QueryRendererContextShPtr& ctx, const QueryDataTableShPtr& dataPtr);

  void _initialize(const XformShPtr& ptr, const rapidjson::Value& obj, const rapidjson::Pointer& objPath) final;
  void _initFromJSONObj(const XformShPtr& ptr, const rapidjson::Value& obj, const rapidjson::Pointer& objPath);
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
