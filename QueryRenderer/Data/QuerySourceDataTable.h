#ifndef QUERYRENDERER_QUERYSOURCEDATATABLE_H_
#define QUERYRENDERER_QUERYSOURCEDATATABLE_H_

#include "Types.h"
#include "BaseQueryDataTable.h"
#include "Transforms/Types.h"
#include "Transforms/AggXform.h"
#include "Transforms/FormulaXform.h"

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
  bool hasAttribute(const std::string& attrName) final;
  std::set<std::string> getAllAttrNames() const final;
  QueryBufferWkPtr getAttributeDataBuffer(const GpuId& gpuId, const std::string& attrName) final;
  std::map<GpuId, QueryBufferWkPtr> getAttributeDataBuffers(const std::string& attrName) final;
  QueryDataType getAttributeType(const std::string& attrName) final;
  ::Rendering::GL::Resources::GLBufferAttrType getAttributeGLType(const std::string& attrName) final;
  ::Rendering::GL::Resources::GLBufferLayoutShPtr getAttributeGLDataLayout(const std::string& attrName) final;
  std::set<GpuId> getUsedGpuIds() const final;

  template <typename T, typename std::enable_if<std::is_arithmetic<T>::value>::type* = nullptr>
  std::vector<T> getTypedVectorData(const std::vector<std::string>& attrs) const {
    CHECK(_xformPtr);
    auto aggXform = dynamic_cast<AggXform*>(_xformPtr.get());
    if (aggXform) {
      return aggXform->getTypedVectorData<T>(attrs);
    }

    auto formulaXform = dynamic_cast<FormulaXform*>(_xformPtr.get());
    if (formulaXform) {
      return formulaXform->getTypedVectorData<T>(attrs);
    }

    THROW_RUNTIME_EX(std::string(*this) +
                     ": Getting typed vector data for sourced data is only supported for aggregate operation types.");
  }

  operator std::string() const final;

 protected:
  std::string _printInfo(bool useClassSuffix = false) const;

 private:
  QueryDataTableShPtr _dataPtr;
  rapidjson::Pointer _dataPtrJsonPath;
  RefCallbackId _dataRefSubscriptionId;
  XformShPtr _xformPtr;
  bool _dirty;

  bool _isInternalCacheUpToDate() final;
  void _updateFromJSONObj(const rapidjson::Value& obj,
                          const rapidjson::Pointer& objPath,
                          const bool force = false) final;
  bool _initGpuResources(const RootCacheShPtr& qrmPerGpuDataPtr) final;

  void _unsubscribeFromDataEvent();
  void _subscribeToDataEvent(const QueryDataTableShPtr& dataPtr);
  void _dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr);

  void _markForDeletion() final;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_QUERYSOURCEDATATABLE_H_
