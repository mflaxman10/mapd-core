#ifndef QUERYRENDERER_QUERYSOURCEDATATABLE_H_
#define QUERYRENDERER_QUERYSOURCEDATATABLE_H_

#include "BaseQueryDataTable.h"
#include "Transforms/AggXform.h"
#include "Transforms/FormulaXform.h"
#include "Transforms/Types.h"
#include "Types.h"

namespace QueryRenderer {

class QuerySourceDataTable : public BaseQueryDataTable, public BaseQueryDataTableJSON {
 public:
  QuerySourceDataTable(const QueryRendererContextShPtr& ctx,
                       const std::string& name,
                       const rapidjson::Value& obj,
                       const rapidjson::Pointer& objPath);
  ~QuerySourceDataTable();

  bool hasData() const final;
  int numRows(const GpuId& gpuId) final;
  bool hasAttribute(const std::string& attrName) const final;
  std::set<std::string> getAllAttrNames() const final;
  QueryBufferWkPtr getAttributeDataBuffer(const GpuId& gpuId,
                                          const std::string& attrName) final;
  std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffers(
      const std::string& attrName) final;
  SQLTypeInfo getAttributeTypeInfo(const std::string& attrName) const final;
  QueryDataType getAttributeType(const std::string& attrName) const final;
  ::Rendering::GL::Resources::GLBufferAttrType getAttributeGLType(
      const std::string& attrName) const final;
  ::Rendering::GL::Resources::GLBufferLayoutShPtr getAttributeGLDataLayout(
      const std::string& attrName) final;
  std::set<GpuId> getUsedGpuIds() const final;

  QueryDataTableShPtr getSourceDataRef() const { return _dataPtr; }
  std::string getSourceTableName() const;

  OpType getAttributeOpType(const std::string& attrName) const;
  bool isVectorAttribute(const std::string& attrName) const;

  template <typename T,
            typename std::enable_if<std::integral_constant<
                bool,
                std::is_arithmetic<T>::value ||
                    std::is_same<std::string, typename std::remove_cv<T>::type>::value>::
                                        value>::type* = nullptr>
  std::vector<T> getTypedVectorData(const std::string& attr) const {
    CHECK(_xformPtr);
    CudaMappedBuffers mappedBuffers(_ctx->getCudaMgr(), _ctx->getRootGpuCache().get());

    RUNTIME_EX_ASSERT(_xformPtr->hasOutput(attr),
                      std::string(*this) + ": Cannot evaluate operator for output \"" +
                          attr + "\". The output does not exist.");

    auto opPtr = _xformPtr->getOutputOp(attr);
    CHECK(opPtr);
    if (opPtr->isVectorOp()) {
      auto evalResult = opPtr->evaluateVector<T>(_name, &mappedBuffers);
      LOG_IF(INFO, !evalResult.eval_finished)
          << "Distributed transform evaluation for output \"" << attr
          << "\" will be continued on the "
          << (_ctx->isAggregatorRender() ? "leaves" : "aggregator") << ".";
      return evalResult.vector;
    }
    auto evalResult = opPtr->evaluateValue<T>(_name, &mappedBuffers);
    LOG_IF(INFO, !evalResult.eval_finished)
        << "Distributed transform evaluation for output \"" << attr
        << "\" will be continued on the "
        << (_ctx->isAggregatorRender() ? "leaves" : "aggregator") << ".";
    return {evalResult.value};
  }

  template <typename T,
            typename std::enable_if<std::is_arithmetic<T>::value>::type* = nullptr>
  std::vector<T> getTypedVectorData(const std::vector<std::string>& attrs) const {
    CHECK(_xformPtr);
    std::vector<T> rtnvals;

    CudaMappedBuffers mappedBuffers(_ctx->getCudaMgr(), _ctx->getRootGpuCache().get());
    for (const auto& attr : attrs) {
      RUNTIME_EX_ASSERT(_xformPtr->hasOutput(attr),
                        std::string(*this) + ": Cannot evaluate operator for output \"" +
                            attr + "\". The output does not exist.");

      auto opPtr = _xformPtr->getOutputOp(attr);
      CHECK(opPtr);
      RUNTIME_EX_ASSERT(!opPtr->isVectorOp(),
                        std::string(*this) +
                            ": Cannot evaluate operator. It is an operator resulting in "
                            "a array, which is not supported.");

      auto evalResult = opPtr->evaluateValue<T>(_name, &mappedBuffers);
      LOG_IF(INFO, !evalResult.eval_finished)
          << "Distributed transform evaluation for output \"" << attr
          << "\" will be continued on the "
          << (_ctx->isAggregatorRender() ? "leaves" : "aggregator") << ".";

      rtnvals.push_back(evalResult.value);
    }

    return rtnvals;
  }

  operator std::string() const final;

 protected:
  std::string _printInfo(bool useClassSuffix = false) const;

 private:
  QueryDataTableShPtr _dataPtr;
  RefCallbackId _dataRefSubscriptionId;
  XformShPtr _xformPtr;
  bool _justUpdated;

  bool _isInternalCacheUpToDate() final;
  void _updateFromJSONObj(const rapidjson::Value& obj,
                          const rapidjson::Pointer& objPath,
                          const bool force = false) final;
  bool _initGpuResources(const RootCacheShPtr& qrmPerGpuDataPtr) final;

  void _unsubscribeFromDataEvent();
  void _subscribeToDataEvent(const QueryDataTableShPtr& dataPtr);
  void _dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr);

  void _markForDeletion() final;
  void _markAggXformsDirtyAfterRenderStep() {
    CHECK(_xformPtr);
    _xformPtr->_markAggOpsDirtyAfterRenderStep(_name);
  }

  void _postJSONUpdate() final {
    _xformPtr->_clearNonPublicFacingOpDataAfterVegaUpdate();
    _justUpdated = false;
  }

  static const std::string xformProp;

  friend class QueryRendererContext;
};

// specializations
template <>
std::vector<std::string> QuerySourceDataTable::getTypedVectorData<std::string>(
    const std::string& attr) const;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYSOURCEDATATABLE_H_
