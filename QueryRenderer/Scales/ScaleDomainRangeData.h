#ifndef QUERYRENDERER_SCALES_SCALEDOMAINRANGEDATA_H_
#define QUERYRENDERER_SCALES_SCALEDOMAINRANGEDATA_H_

#include "Types.h"
#include "Utils.h"
#include "../Types.h"
#include "../Data/Types.h"
#include "../Data/QueryDataTable.h"
#include "../Data/QuerySourceDataTable.h"
#include "../QueryRendererContext.h"
#include "../Utils/StringUtils.h"
#include "../Utils/NumericUtils.h"
#include "../Marks/Enums.h"
#include <Rendering/Renderer/GL/TypeGL.h>
#include <vector>

#include "rapidjson/document.h"
#include "rapidjson/pointer.h"

namespace QueryRenderer {

class BaseScaleDomainRangeData {
 public:
  BaseScaleDomainRangeData(BaseScale* prntScale,
                           const QueryRendererContextShPtr& ctx,
                           const bool isDomain,
                           const std::string& name,
                           const QueryDataType dataType,
                           const bool useString = false)
      : _prntScale(prntScale),
        _ctx(ctx),
        _isDomain(isDomain),
        _name(name),
        _dataType(dataType),
        _useString(useString),
        _dataRefSubscriptionId(0),
        _justUpdated(false) {}
  virtual ~BaseScaleDomainRangeData() {}
  virtual int size() const = 0;
  QueryDataType getType() const { return _dataType; }
  virtual const ::Rendering::GL::TypeGLShPtr& getTypeGL() = 0;
  virtual const std::type_info& getTypeInfo() const = 0;
  virtual void evalToJSON(rapidjson::Writer<rapidjson::StringBuffer>& writer) const = 0;

  bool isDomain() const { return _isDomain; }
  std::string getName() const { return _name; }
  bool useString() const { return _useString; }

  void updateJSONPath(const rapidjson::Pointer& objPath, const bool updating) {
    // _jsonPath should only be updated via this function
    _jsonPath = objPath.Append(_name.c_str(), _name.length());
    _justUpdated = updating;
  }

  bool hasDataRef() const { return _dataRefPtr != nullptr; }
  QueryDataTableShPtr getDataRef() const { return _dataRefPtr; }

  virtual operator std::string() const = 0;

 protected:
  BaseScale* _prntScale;
  QueryRendererContextShPtr _ctx;
  const bool _isDomain;
  const std::string _name;
  const QueryDataType _dataType;
  const bool _useString;
  rapidjson::Pointer _jsonPath;

  void _subscribeToDataEvent(const QueryDataTableShPtr& dataRefPtr);
  void _unsubscribeFromDataEvent();

  static std::string validateArrayColsFromDataRef(const std::vector<std::string>& columnNames,
                                                  const QuerySourceDataTable* sourcedDataPtr) {
    std::vector<std::string> arraycols;
    for (const auto& columnName : columnNames) {
      if (sourcedDataPtr->isVectorAttribute(columnName)) {
        arraycols.push_back(columnName);
      }
    }
    const auto arraycnt = arraycols.size();
    if (arraycnt > 1 || (arraycnt == 1 && columnNames.size() != 1)) {
      throw std::runtime_error((arraycnt == 1
                                    ? "Data column " + arraycols[0] + " is an array column, but there are " +
                                          std::to_string(columnNames.size()) +
                                          " columns attempted to be retrieved from the " + sourcedDataPtr->getName() +
                                          " data table."
                                    : to_string(arraycols) + " are all array columns.") +
                               " When an array column is being referenced, it must be the only column.");
    }

    return (arraycnt ? arraycols[0] : "");
  }

 private:
  QueryDataTableShPtr _dataRefPtr;
  RefCallbackId _dataRefSubscriptionId;
  bool _justUpdated;

  void _dataRefUpdateCB(RefEventType refEventType, const RefObjShPtr& refObjPtr);

  virtual std::pair<bool, bool> _updateDataFromDataRef(const ScaleType type,
                                                       const rapidjson::Value& dataObj,
                                                       const QueryDataTableShPtr& dataRefPtr) {
    CHECK(false);
    return std::make_pair(false, false);
  }

  void _markForDeletion() { _unsubscribeFromDataEvent(); }

  void _postJSONUpdate() { _justUpdated = false; }

  friend class BaseScale;
};

template <typename T>
class ScaleDomainRangeData : public BaseScaleDomainRangeData {
 public:
  ScaleDomainRangeData(BaseScale* prntScale,
                       const QueryRendererContextShPtr& ctx,
                       const bool isDomain,
                       const std::string& name,
                       const QueryDataType dataType,
                       const bool useString = false)
      : BaseScaleDomainRangeData(prntScale, ctx, isDomain, name, dataType, useString),
        _vectorPtr(nullptr),
        _cachedTypeGL(nullptr),
        _propCbSubscriptionId(0) {}
  ScaleDomainRangeData(BaseScale* prntScale,
                       const QueryRendererContextShPtr& ctx,
                       const bool isDomain,
                       const std::string& name,
                       const QueryDataType dataType,
                       size_t size,
                       bool useString = false)
      : BaseScaleDomainRangeData(prntScale, ctx, isDomain, name, dataType, useString),
        _vectorPtr(new std::vector<T>(size)),
        _cachedTypeGL(nullptr),
        _propCbSubscriptionId(0) {}

  ~ScaleDomainRangeData() {
    _unsubscribePropCB();
    _unsubscribeFromDataEvent();
  }

  void initializeFromJSONObj(const rapidjson::Value& obj,
                             const rapidjson::Pointer& objPath,
                             const ScaleType type,
                             bool& sizeChanged,
                             bool& valsChanged,
                             std::function<void(const T&)> validateValFunc)  // NOTE: we're storing this validate func
                                                                             // for later use. Need to be careful when
                                                                             // using lambdas
  {
    sizeChanged = false;
    valsChanged = false;

    rapidjson::Value::ConstMemberIterator mitr;
    rapidjson::Value::ConstValueIterator vitr;

    bool isObject = false, isString = false;
    QueryDataTableShPtr tablePtr;

    mitr = obj.FindMember(_name.c_str());
    RUNTIME_EX_ASSERT(mitr != obj.MemberEnd(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getUserWidgetIds(), obj, "scale objects must have a \"" + _name + "\" property."));

    if (!_ctx->isJSONCacheUpToDate(_jsonPath, mitr->value)) {
      updateJSONPath(objPath, true);
      if (_useString) {
        RUNTIME_EX_ASSERT(((isObject = mitr->value.IsObject()) || (isString = mitr->value.IsString()) ||
                           (mitr->value.IsArray() && mitr->value.Size())),
                          RapidJSONUtils::getJsonParseErrorStr(
                              _ctx->getUserWidgetIds(), mitr->value, "scale " + _name + " is invalid."));
      } else {
        RUNTIME_EX_ASSERT(((isObject = mitr->value.IsObject()) || (mitr->value.IsArray() && mitr->value.Size())),
                          RapidJSONUtils::getJsonParseErrorStr(
                              _ctx->getUserWidgetIds(), mitr->value, "scale " + _name + " is invalid."));
      }

      if (!isString) {
        _unsubscribePropCB();
      }

      const rapidjson::Value& jsonObj = mitr->value;

      int prevSz = (_vectorPtr ? _vectorPtr->size() : 0);
      _validateValFunc = validateValFunc;
      if (isObject) {
        RUNTIME_EX_ASSERT(_isDomain,
                          RapidJSONUtils::getJsonParseErrorStr(
                              _ctx->getUserWidgetIds(), jsonObj, "Only domains support data references currently"));

        const auto& dataObj = mitr->value;
        RUNTIME_EX_ASSERT(
            (mitr = jsonObj.FindMember("data")) != jsonObj.MemberEnd() && mitr->value.IsString(),
            RapidJSONUtils::getJsonParseErrorStr(
                _ctx->getUserWidgetIds(), jsonObj, "scale data reference must have a \"data\" string property."));
        tablePtr = _ctx->getDataTable(mitr->value.GetString());

        // TODO(croot): if we support data references in places other than scale domain/ranges, then
        // we should create a data ref object: https://vega.github.io/vega/docs/scales/#dataref
        // It seems that vega only supports data references at the scale level, so this would be ok
        // for now, but it'd be better to create a dataref class/struct.
        _unsubscribeFromDataEvent();
        _updateDataFromDataRef(type, dataObj, tablePtr);
        _subscribeToDataEvent(tablePtr);
      } else {
        _unsubscribeFromDataEvent();
        if (isString) {
          _setFromStringValue(mitr->value.GetString(), type);
        } else {
          _vectorPtr.reset(new std::vector<T>(jsonObj.Capacity()));

          // gather all the items
          size_t idx = 0;
          for (vitr = jsonObj.Begin(); vitr != jsonObj.End(); ++vitr, ++idx) {
            _setItem(idx, *vitr);
          }
        }

        if (validateValFunc) {
          CHECK(_vectorPtr);
          for (const auto& val : (*_vectorPtr)) {
            validateValFunc(val);
          }
        }
      }

      int newSz = (_vectorPtr ? _vectorPtr->size() : 0);

      // only need to regenerate the shader if the size of the
      // scale data changed, but we need to update any coerced
      // values if the scale's values changed, which means
      // we need to distinguish between when the size of the
      // data changed vs only the values changed.
      valsChanged = true;
      sizeChanged = (prevSz != newSz);
    } else {
      updateJSONPath(objPath, false);
    }
  }

  int size() const { return (_vectorPtr == nullptr ? 0 : _vectorPtr->size()); }

  double getDifference(const double divisor = 1) const {
    int sz = size();
    RUNTIME_EX_ASSERT(sz > 0, "Cannot get difference from an empty domain/range.");
    return double((*_vectorPtr)[sz - 1] - (*_vectorPtr)[0]) / divisor;
  }

  std::vector<T>& getVectorDataRef() {
    CHECK(_vectorPtr);
    return *_vectorPtr;
  }
  std::vector<T> getVectorData(std::function<T(const T&)> domainValConvert = nullptr) const {
    CHECK(_vectorPtr);
    auto rtn = *_vectorPtr;
    if (domainValConvert) {
      std::transform(rtn.begin(), rtn.end(), rtn.begin(), domainValConvert);
    }
    return rtn;
  }

  void evalToJSON(rapidjson::Writer<rapidjson::StringBuffer>& writer) const final {
    writer.Key(_name.c_str());
    writer.StartArray();
    for (const auto& val : *_vectorPtr) {
      RapidJSONUtils::writeValToJSON(writer, val);
    }
    writer.EndArray();
  }

  static T getNullValue() { return ::QueryRenderer::getNullValue<T>(); }

  const ::Rendering::GL::TypeGLShPtr& getTypeGL() {
    if (!_cachedTypeGL) {
      auto rootGpuCache = _ctx->getRootGpuCache();
      CHECK(rootGpuCache);
      _cachedTypeGL = TypeToQueryDataTypeSelector<T>::getTypeGLPtr(rootGpuCache->supportedExtensions);
    }
    return _cachedTypeGL;
  }

  inline const std::type_info& getTypeInfo() const { return typeid(T); }

  static T getDataValueFromJSONObj(const rapidjson::Value& obj) { return RapidJSONUtils::getNumValFromJSONObj<T>(obj); }

  operator std::string() const { return "ScaleDomainRangeData<" + std::string(typeid(T).name()) + ">(" + _name + ")"; }

 private:
  std::shared_ptr<std::vector<T>> _vectorPtr;
  ::Rendering::GL::TypeGLShPtr _cachedTypeGL;
  PropUpdateCallbackId _propCbSubscriptionId;
  std::function<void(const T&)> _validateValFunc;

  std::vector<T> _getDataFromEmbeddedDataRef(const std::vector<std::string>& columnNames,
                                             BaseQueryDataTable* dataRefPtr) {
    CHECK(columnNames.size() == 1);
    const auto& columnName = columnNames[0];

    DataColumnShPtr columnPtr;
    auto dataTablePtr = dynamic_cast<DataTable*>(dataRefPtr);
    if (dataTablePtr) {
      columnPtr = dataTablePtr->getColumn(columnName);
    } else {
      auto polyDataTablePtr = dynamic_cast<PolyDataTable*>(dataRefPtr);

      if (polyDataTablePtr == nullptr) {
        throw std::runtime_error(
            "Unsupported data reference table type. Data reference "
            "is not a vertex or poly buffer-based data table.");
      }

      columnPtr = polyDataTablePtr->getColumn(columnName);
    }

    auto dataColumnPtr = dynamic_cast<TDataColumn<T>*>(columnPtr.get());

    if (dataColumnPtr == nullptr) {
      throw std::runtime_error("Data column " + columnName + " is of type " + to_string(columnPtr->getColumnType()) +
                               " is not compatible with domain/range data of type " + to_string(getType()));
    }

    _vectorPtr = dataColumnPtr->getColumnData();
    std::pair<T, T> minmaxDomain = dataColumnPtr->getExtrema();
    return {minmaxDomain.first, minmaxDomain.second};
  }

  std::vector<T> _getDataFromSourcedDataRef(const std::vector<std::string>& columnNames,
                                            BaseQueryDataTable* dataRefPtr) {
    auto sourcedDataPtr = dynamic_cast<QuerySourceDataTable*>(dataRefPtr);
    CHECK(sourcedDataPtr);
    const auto arraycol = BaseScaleDomainRangeData::validateArrayColsFromDataRef(columnNames, sourcedDataPtr);
    return (arraycol.size() ? sourcedDataPtr->getTypedVectorData<T>(arraycol)
                            : sourcedDataPtr->getTypedVectorData<T>(columnNames));
  }

  virtual std::pair<bool, bool> _updateDataFromDataRef(const ScaleType type,
                                                       const rapidjson::Value& dataObj,
                                                       const QueryDataTableShPtr& dataRefPtr) final {
    auto tableType = dataRefPtr->getType();
    RUNTIME_EX_ASSERT(tableType == QueryDataTableType::EMBEDDED || tableType == QueryDataTableType::SOURCED,
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getUserWidgetIds(),
                          dataObj,
                          "scale data references only support JSON-embedded or sourced data tables currently."));

    auto columnNames = getFieldsFromDataRef(dataObj, _ctx, dataRefPtr);
    CHECK(columnNames.size());

    const auto prevSz = (_vectorPtr ? _vectorPtr->size() : 0);
    if (!_vectorPtr) {
      _vectorPtr.reset(new std::vector<T>());
    }
    if (tableType == QueryDataTableType::EMBEDDED) {
      if (type == ScaleType::LINEAR || type == ScaleType::QUANTIZE) {
        try {
          (*_vectorPtr) = _getDataFromEmbeddedDataRef(columnNames, dataRefPtr.get());
        } catch (std::exception& e) {
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(_ctx->getUserWidgetIds(), dataObj, e.what()));
        }
      }
    } else {
      try {
        (*_vectorPtr) = _getDataFromSourcedDataRef(columnNames, dataRefPtr.get());
      } catch (std::exception& e) {
        THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(_ctx->getUserWidgetIds(), dataObj, e.what()));
      }
    }
    if (_validateValFunc) {
      CHECK(_vectorPtr);
      for (const auto& val : (*_vectorPtr)) {
        _validateValFunc(val);
      }
    }
    const auto newSz = (_vectorPtr ? _vectorPtr->size() : 0);
    return std::make_pair(newSz != prevSz, true);
  }

  void _setItem(size_t idx, const rapidjson::Value& obj) { (*_vectorPtr)[idx] = getDataValueFromJSONObj(obj); }

  void _widthHeightUpdateCB(const size_t newval, const size_t oldval) {
    CHECK(_vectorPtr && _vectorPtr->size() == 2);
    (*_vectorPtr)[0] = T(0);
    (*_vectorPtr)[1] = static_cast<T>(newval);
    if (_validateValFunc) {
      _validateValFunc((*_vectorPtr)[0]);
      _validateValFunc((*_vectorPtr)[1]);
    }
  }

  void _setupWidthHeightPropCB(const std::string& propName) {
    // setup callbacks for width/height updates
    auto cb =
        std::bind(&ScaleDomainRangeData<T>::_widthHeightUpdateCB, this, std::placeholders::_1, std::placeholders::_2);
    _propCbSubscriptionId = _ctx->subscribeToPropEvent(propName, cb);
  }

  void _unsubscribePropCB() {
    if (_propCbSubscriptionId) {
      _ctx->unsubscribeFromPropEvent(_propCbSubscriptionId);
      _propCbSubscriptionId = 0;
    }
  }

  void _setFromStringValue(const std::string& strVal, const ScaleType type) {
    bool isWidth = false, isHeight = false;
    auto lowercase = makeLowerCase(strVal);
    if (isQuantitativeScale(type) && ((isWidth = (lowercase == "width")) || (isHeight = (lowercase == "height")))) {
      T max = 0;
      if (isWidth) {
        max = static_cast<T>(_ctx->getWidth());
      } else {
        max = static_cast<T>(_ctx->getHeight());
      }
      _vectorPtr.reset(new std::vector<T>({0, max}));
      _setupWidthHeightPropCB(lowercase);
    } else {
      _unsubscribePropCB();
      if (type == ScaleType::ORDINAL && (lowercase == "symbol")) {
        _vectorPtr.reset(new std::vector<T>(static_cast<int>(SymbolShapeType::MAX_SHAPE_TYPE)));
        for (int i = 0; i < static_cast<int>(SymbolShapeType::MAX_SHAPE_TYPE); ++i) {
          (*_vectorPtr)[i] = static_cast<T>(i);
        }
      } else {
        THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr("string value \"" + strVal + "\" for scale type " +
                                                              to_string(type) + " for domain/range is invalid."));
      }
    }
  }
};

/*
 * RGBA specializations
 */
template <>
double ScaleDomainRangeData<::Rendering::Colors::ColorRGBA>::getDifference(const double divisor) const;

template <>
::Rendering::Colors::ColorRGBA ScaleDomainRangeData<::Rendering::Colors::ColorRGBA>::getDataValueFromJSONObj(
    const rapidjson::Value& obj);

template <>
std::pair<bool, bool> ScaleDomainRangeData<::Rendering::Colors::ColorRGBA>::_updateDataFromDataRef(
    const ScaleType type,
    const rapidjson::Value& dataObj,
    const QueryDataTableShPtr& tablePtr);

template <>
void ScaleDomainRangeData<::Rendering::Colors::ColorRGBA>::_setFromStringValue(const std::string& strVal,
                                                                               const ScaleType type);
/*
 * HSL specializations
 */
template <>
double ScaleDomainRangeData<::Rendering::Colors::ColorHSL>::getDifference(const double divisor) const;

template <>
::Rendering::Colors::ColorHSL ScaleDomainRangeData<::Rendering::Colors::ColorHSL>::getDataValueFromJSONObj(
    const rapidjson::Value& obj);

template <>
std::pair<bool, bool> ScaleDomainRangeData<::Rendering::Colors::ColorHSL>::_updateDataFromDataRef(
    const ScaleType type,
    const rapidjson::Value& dataObj,
    const QueryDataTableShPtr& tablePtr);

template <>
void ScaleDomainRangeData<::Rendering::Colors::ColorHSL>::_setFromStringValue(const std::string& strVal,
                                                                              const ScaleType type);

/*
 * LAB specializations
 */
template <>
double ScaleDomainRangeData<::Rendering::Colors::ColorLAB>::getDifference(const double divisor) const;

template <>
::Rendering::Colors::ColorLAB ScaleDomainRangeData<::Rendering::Colors::ColorLAB>::getDataValueFromJSONObj(
    const rapidjson::Value& obj);

template <>
std::pair<bool, bool> ScaleDomainRangeData<::Rendering::Colors::ColorLAB>::_updateDataFromDataRef(
    const ScaleType type,
    const rapidjson::Value& dataObj,
    const QueryDataTableShPtr& tablePtr);

template <>
void ScaleDomainRangeData<::Rendering::Colors::ColorLAB>::_setFromStringValue(const std::string& strVal,
                                                                              const ScaleType type);

/*
 * HCL specializations
 */
template <>
double ScaleDomainRangeData<::Rendering::Colors::ColorHCL>::getDifference(const double divisor) const;

template <>
::Rendering::Colors::ColorHCL ScaleDomainRangeData<::Rendering::Colors::ColorHCL>::getDataValueFromJSONObj(
    const rapidjson::Value& obj);

template <>
std::pair<bool, bool> ScaleDomainRangeData<::Rendering::Colors::ColorHCL>::_updateDataFromDataRef(
    const ScaleType type,
    const rapidjson::Value& dataObj,
    const QueryDataTableShPtr& tablePtr);

template <>
void ScaleDomainRangeData<::Rendering::Colors::ColorHCL>::_setFromStringValue(const std::string& strVal,
                                                                              const ScaleType type);

/*
 * string specializations
 */
template <>
double ScaleDomainRangeData<std::string>::getDifference(const double divisor) const;

template <>
std::string ScaleDomainRangeData<std::string>::getDataValueFromJSONObj(const rapidjson::Value& obj);

template <>
std::vector<std::string> ScaleDomainRangeData<std::string>::_getDataFromEmbeddedDataRef(
    const std::vector<std::string>& columnNames,
    BaseQueryDataTable* dataRefPtr);

template <>
std::vector<std::string> ScaleDomainRangeData<std::string>::_getDataFromSourcedDataRef(
    const std::vector<std::string>& columnNames,
    BaseQueryDataTable* dataRefPtr);

template <>
void ScaleDomainRangeData<std::string>::_setFromStringValue(const std::string& strVal, const ScaleType type);

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_SCALEDOMAINRANGEDATA_H_
