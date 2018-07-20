#ifndef QUERYRENDERER_AGGXFORM_H_
#define QUERYRENDERER_AGGXFORM_H_

#include <Rendering/Renderer/GL/Resources/GLLayoutBuffer.h>
#include <boost/multi_index/composite_key.hpp>
#include <boost/multi_index/global_fun.hpp>
#include <boost/multi_index/mem_fun.hpp>
#include <boost/multi_index_container.hpp>
#include "../../QueryRendererContext.h"
#include "AggXformOp.h"
#include "BaseXform.h"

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
              ::boost::multi_index::
                  const_mem_fun<AggOp, std::string, &AggOp::getInputAttrName>>,
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<OpByNameAndType>,
              ::boost::multi_index::composite_key<
                  AggOp,
                  ::boost::multi_index::
                      const_mem_fun<AggOp, std::string, &AggOp::getInputAttrName>,
                  ::boost::multi_index::global_fun<const XformOp&,
                                                   std::string,
                                                   &XformOp::serializeOperatorProps>>>>>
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

 private:
  AggXform(const QueryRendererContextShPtr& ctx, const QueryDataTableShPtr& dataPtr);

  void _initialize(const XformShPtr& ptr,
                   const rapidjson::Value& obj,
                   const rapidjson::Pointer& objPath) final;
  void _initFromJSONObj(const XformShPtr& ptr,
                        const rapidjson::Value& obj,
                        const rapidjson::Pointer& objPath);
  void _markAggOpsDirtyAfterRenderStepInternal(const std::string& evaluatorName) final;
  void _clearNonPublicFacingOpDataAfterVegaUpdateInternal() final;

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
