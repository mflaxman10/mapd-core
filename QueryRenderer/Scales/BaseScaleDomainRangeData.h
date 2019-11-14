#ifndef QUERYRENDERER_SCALES_BASESCALEDOMAINRANGEDATA_H_
#define QUERYRENDERER_SCALES_BASESCALEDOMAINRANGEDATA_H_

#include "../Data/Types.h"
#include "../Types.h"
#include "Types.h"

#include "../JSONRefObject.h"
#include "rapidjson/document.h"
#include "rapidjson/pointer.h"

#include <string>

namespace QueryRenderer {

class BaseScaleDomainRangeData {
 public:
  BaseScaleDomainRangeData(QueryRendererContext& ctx,
                           const bool isDomain,
                           const std::string& name,
                           const QueryDataType dataType,
                           const bool useString = false)
      : _prntScale(nullptr)
      , _ctx(ctx)
      , _isDomain(isDomain)
      , _name(name)
      , _dataType(dataType)
      , _useString(useString)
      , _dataRefSubscriptionId(0)
      , _justUpdated(false) {}
  virtual ~BaseScaleDomainRangeData() {}

  //
  // Required
  //
  virtual uint32_t size() const = 0;  // TODO(scb): 32-bits enough?
  QueryDataType getType() const { return _dataType; }
  virtual const ::GfxDriver::TypeGLSLShPtr& getTypeGLSL() = 0;
  virtual const std::type_info& getTypeInfo() const = 0;

  virtual rapidjson::Value toJSON(
      rapidjson::Document::AllocatorType& allocator) const = 0;

  //
  // Basic properties
  //
  bool isDomain() const { return _isDomain; }
  std::string getName() const { return _name; }
  bool useString() const { return _useString; }

  //
  // Parsing and updates
  //
  JSONLocation getJSONLocation();
  void updateJSONPath(const rapidjson::Pointer& objPath, const bool updating);
  void postJSONUpdate();
  void markForDeletion();

  //
  // DataRef access
  //
  bool hasDataRef() const { return _dataRefPtr != nullptr; }
  QueryDataTableShPtr getDataRef() const { return _dataRefPtr; }

  // Scale binding
  void setParentScale(BaseScale* parent) { _prntScale = parent; }

  // Logging
  virtual operator std::string() const = 0;

 protected:
  BaseScale* _prntScale;
  QueryRendererContext& _ctx;
  const bool _isDomain;
  const std::string _name;
  const QueryDataType _dataType;
  const bool _useString;
  rapidjson::Pointer _jsonPath;

  void _subscribeToDataEvent(const QueryDataTableShPtr& dataRefPtr);
  void _unsubscribeFromDataEvent();

  static std::string validateArrayColsFromDataRef(
      const std::vector<std::string>& columnNames,
      const QuerySourceDataTable* sourcedDataPtr);

 private:
  QueryDataTableShPtr _dataRefPtr;
  RefCallbackId _dataRefSubscriptionId;
  bool _justUpdated;

  void _dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr);

  virtual std::pair<bool, bool> _updateDataFromDataRef(
      const ScaleType type,
      const JSONLocation& data_loc,
      const QueryDataTableShPtr& dataRefPtr) {
    CHECK(false);
    return std::make_pair(false, false);
  }
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_BASESCALEDOMAINRANGEDATA_H_