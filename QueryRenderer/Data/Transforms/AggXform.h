#ifndef QUERYRENDERER_AGGXFORM_H_
#define QUERYRENDERER_AGGXFORM_H_

#include "BaseXform.h"
#include "AggXformOp.h"
#include "../../QueryRendererContext.h"
#include <Rendering/Renderer/GL/Resources/GLLayoutBuffer.h>
#include <boost/multi_index_container.hpp>
#include <boost/multi_index/mem_fun.hpp>
#include <boost/multi_index/composite_key.hpp>

namespace QueryRenderer {

using ::Rendering::GL::Resources::GLLayoutManagerBuffer;

class AggXform : public BaseXform {
 public:
  struct OpByName {};
  struct OpByNameAndType {};
  typedef ::boost::multi_index_container<
      AggOpShPtr,
      ::boost::multi_index::indexed_by<
          ::boost::multi_index::hashed_non_unique<
              ::boost::multi_index::tag<OpByName>,
              ::boost::multi_index::const_mem_fun<AggOp, std::string, &AggOp::getInputAttrName>>,
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<OpByNameAndType>,
              ::boost::multi_index::composite_key<
                  AggOp,
                  ::boost::multi_index::const_mem_fun<AggOp, std::string, &AggOp::getInputAttrName>,
                  ::boost::multi_index::const_mem_fun<XformOp, OpType, &XformOp::getOpType>>>>>
      OperatorMap;
  typedef OperatorMap::index<OpByName>::type OperatorMap_by_Name;
  typedef OperatorMap::index<OpByNameAndType>::type OperatorMap_by_NameAndType;

  ~AggXform() {}

  bool hasData() const final { return true; }
  int numRows(const GpuId& gpuId) final { return 1; }

  XformType getXformType() const final { return XformType::AGGREGATE; }
  bool hasOutput(const std::string& output) const final;
  const XformOpShPtr getOutputOp(const std::string& output) const final;
  operator std::string() const final;
  std::set<std::string> getAllOutputNames() const final;

  template <typename T, typename std::enable_if<std::is_arithmetic<T>::value>::type* = nullptr>
  std::vector<T> getTypedVectorData(const std::string& evaluatorName, const std::vector<std::string>& attrs) const {
    std::vector<T> rtnvals;
    CHECK(_dataPtr);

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
                     LOG_IF(INFO, evalResult.eval_finished) << "Leaf evaluation for aggregate transform output \""
                                                            << attr << "\" will be completed on the aggregator.";
                     return evalResult.value;
                   });

    return rtnvals;
  }

 private:
  AggXform(const QueryRendererContextShPtr& ctx, const QueryDataTableShPtr& dataPtr);

  void _initialize(const XformShPtr& ptr, const rapidjson::Value& obj, const rapidjson::Pointer& objPath) final;
  void _initFromJSONObj(const XformShPtr& ptr, const rapidjson::Value& obj, const rapidjson::Pointer& objPath);
  void _markAggOpsDirtyAfterRenderStepInternal(const std::string& evaluatorName) final;

  OperatorMap _ops;
  OperatorMap _tmpops;
  std::unordered_map<std::string, std::pair<int, std::shared_ptr<XformOp>>> _outputs;

  friend XformShPtr createTransform(const QueryRendererContextShPtr&,
                                    const QueryDataTableShPtr&,
                                    const rapidjson::Value&,
                                    const rapidjson::Pointer&);
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_AGGXFORM_H_
