#ifndef QUERYRENDERER_SCALES_SCALEDOMAINRANGEDATA_H_
#define QUERYRENDERER_SCALES_SCALEDOMAINRANGEDATA_H_

#include "Types.h"
#include "Utils.h"

#include "../Data/QueryDataTable.h"
#include "../Data/QuerySourceDataTable.h"
#include "../Data/Types.h"
#include "../Marks/Enums.h"
#include "../QueryRendererContext.h"
#include "../Types.h"
#include "../Utils/NumericUtils.h"
#include "../Utils/StringUtils.h"

#include <GfxDriver/Drivers/GL/TypeGL.h>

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
      : _prntScale(prntScale)
      , _ctx(ctx)
      , _isDomain(isDomain)
      , _name(name)
      , _dataType(dataType)
      , _useString(useString)
      , _dataRefSubscriptionId(0)
      , _justUpdated(false) {}
  virtual ~BaseScaleDomainRangeData() {}
  virtual int size() const = 0;
  QueryDataType getType() const { return _dataType; }
  virtual const ::GfxDriver::GL::TypeGLShPtr& getTypeGL() = 0;
  virtual const std::type_info& getTypeInfo() const = 0;
  virtual rapidjson::Value toJSON(
      rapidjson::Document::AllocatorType& allocator) const = 0;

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

  static std::string validateArrayColsFromDataRef(
      const std::vector<std::string>& columnNames,
      const QuerySourceDataTable* sourcedDataPtr) {
    std::vector<std::string> arraycols;
    for (const auto& columnName : columnNames) {
      if (sourcedDataPtr->isVectorAttribute(columnName)) {
        arraycols.push_back(columnName);
      }
    }
    const auto arraycnt = arraycols.size();
    if (arraycnt > 1 || (arraycnt == 1 && columnNames.size() != 1)) {
      throw std::runtime_error(
          (arraycnt == 1
               ? "Data column " + arraycols[0] + " is an array column, but there are " +
                     std::to_string(columnNames.size()) +
                     " columns attempted to be retrieved from the " +
                     sourcedDataPtr->getName() + " data table."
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

  virtual std::pair<bool, bool> _updateDataFromDataRef(
      const ScaleType type,
      const JSONLocation& data_loc,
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
      : BaseScaleDomainRangeData(prntScale, ctx, isDomain, name, dataType, useString)
      , _vectorPtr(nullptr)
      , _cachedTypeGL(nullptr)
      , _propCbSubscriptionId(0) {}
  ScaleDomainRangeData(BaseScale* prntScale,
                       const QueryRendererContextShPtr& ctx,
                       const bool isDomain,
                       const std::string& name,
                       const QueryDataType dataType,
                       size_t size,
                       bool useString = false)
      : BaseScaleDomainRangeData(prntScale, ctx, isDomain, name, dataType, useString)
      , _vectorPtr(std::make_shared<std::vector<T>>(size))
      , _cachedTypeGL(nullptr)
      , _propCbSubscriptionId(0) {}

  ~ScaleDomainRangeData() {
    _unsubscribePropCB();
    _unsubscribeFromDataEvent();
  }

  void initializeFromJSONObj(
      const JSONLocation& json_loc,
      const ScaleType type,
      bool& sizeChanged,
      bool& valsChanged,
      std::function<void(const T&)> validateValFunc)  // NOTE: we're storing this validate
                                                      // func for later use. Need to be
                                                      // careful when using lambdas
  {
    sizeChanged = false;
    valsChanged = false;
    bool isObject = false, isString = false;
    QueryDataTableShPtr tablePtr;

    const auto domainrange_loc = json_loc.getMember(_name);
    RUNTIME_EX_ASSERT(domainrange_loc.isValid(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getRenderSession(),
                          json_loc.getValueRef(),
                          "scale objects must have a \"" + _name + "\" property."));

    if (!_ctx->isJSONCacheUpToDate(_jsonPath, domainrange_loc.getValueRef())) {
      updateJSONPath(json_loc.getPathRef(), true);
      if (_useString) {
        RUNTIME_EX_ASSERT(((isObject = domainrange_loc.isObject()) ||
                           (isString = domainrange_loc.isString()) ||
                           (domainrange_loc.isArray() && domainrange_loc.size())),
                          RapidJSONUtils::getJsonParseErrorStr(
                              _ctx->getRenderSession(),
                              domainrange_loc.getValueRef(),
                              "Invalid type. Must be an object, string, or an array with "
                              "at least 1 element."));
      } else {
        RUNTIME_EX_ASSERT(
            ((isObject = domainrange_loc.isObject()) ||
             (domainrange_loc.isArray() && domainrange_loc.size())),
            RapidJSONUtils::getJsonParseErrorStr(
                _ctx->getRenderSession(),
                domainrange_loc.getValueRef(),
                "Invalid type. Must be an object or an array with at least 1 element."));
      }

      if (!isString) {
        _unsubscribePropCB();
      }

      int prevSz = (_vectorPtr ? _vectorPtr->size() : 0);
      _validateValFunc = validateValFunc;
      if (isObject) {
        RUNTIME_EX_ASSERT(_isDomain,
                          RapidJSONUtils::getJsonParseErrorStr(
                              _ctx->getRenderSession(),
                              domainrange_loc.getValueRef(),
                              "Data references currently only supported by domains"));

        const auto data_loc = domainrange_loc.getMember(JSONSchema_v1::Scales::kDataProp);
        RUNTIME_EX_ASSERT(data_loc.isValid() && data_loc.isString(),
                          RapidJSONUtils::getJsonParseErrorStr(
                              _ctx->getRenderSession(),
                              data_loc.isValid() ? data_loc.getValueRef()
                                                 : domainrange_loc.getValueRef(),
                              "scale data reference must have a \"" +
                                  std::string(JSONSchema_v1::Scales::kDataProp) +
                                  "\" property and it must be a string."));
        tablePtr = _ctx->getDataTable(data_loc.getString());

        // TODO(croot): if we support data references in places other than scale
        // domain/ranges, then we should create a data ref object:
        // https://vega.github.io/vega/docs/scales/#dataref It seems that vega only
        // supports data references at the scale level, so this would be ok for now, but
        // it'd be better to create a dataref class/struct.
        _unsubscribeFromDataEvent();
        _updateDataFromDataRef(type, domainrange_loc, tablePtr);
        _subscribeToDataEvent(tablePtr);
      } else {
        _unsubscribeFromDataEvent();
        if (isString) {
          _setFromStringValue(domainrange_loc, type);
        } else {
          _vectorPtr = std::make_shared<std::vector<T>>(domainrange_loc.size());

          // gather all the items
          for (size_t i = 0; i < domainrange_loc.size(); ++i) {
            const auto domainrange_item_loc = domainrange_loc[i];
            _setItem(i, domainrange_item_loc);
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
      updateJSONPath(json_loc.getPathRef(), false);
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
  std::vector<T> getVectorData(
      std::function<T(const T&)> domainValConvert = nullptr) const {
    CHECK(_vectorPtr);
    auto rtn = *_vectorPtr;
    if (domainValConvert) {
      std::transform(rtn.begin(), rtn.end(), rtn.begin(), domainValConvert);
    }
    return rtn;
  }

  rapidjson::Value toJSON(rapidjson::Document::AllocatorType& allocator) const final {
    rapidjson::Value arrval(rapidjson::kArrayType);
    for (const auto& val : *_vectorPtr) {
      arrval.PushBack(RapidJSONUtils::valToJSON(val, allocator), allocator);
    }
    return arrval;
  }

  static T getNullValue() { return ::QueryRenderer::getNullValue<T>(); }

  const ::GfxDriver::GL::TypeGLShPtr& getTypeGL() {
    if (!_cachedTypeGL) {
      _cachedTypeGL = TypeToQueryDataTypeSelector<T>::getTypeGLPtr(_ctx->supportsInt64());
    }
    return _cachedTypeGL;
  }

  inline const std::type_info& getTypeInfo() const { return typeid(T); }

  static T getDataValueFromJSONObj(const JSONLocation& json_loc) {
    CHECK(json_loc.isValid()) << RapidJSONUtils::getPointerPath(json_loc.getPathRef());
    return RapidJSONUtils::getNumValFromJSONObj<T>(json_loc.getValueRef());
  }

  operator std::string() const {
    return "ScaleDomainRangeData<" + std::string(typeid(T).name()) + ">(" + _name + ")";
  }

 private:
  std::shared_ptr<std::vector<T>> _vectorPtr;
  ::GfxDriver::GL::TypeGLShPtr _cachedTypeGL;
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
      throw std::runtime_error("Data column " + columnName + " is of type " +
                               to_string(columnPtr->getColumnType()) +
                               " is not compatible with domain/range data of type " +
                               to_string(getType()));
    }

    std::pair<T, T> minmaxDomain = dataColumnPtr->getExtrema();
    return {minmaxDomain.first, minmaxDomain.second};
  }

  std::vector<T> _getDataFromSourcedDataRef(const std::vector<std::string>& columnNames,
                                            BaseQueryDataTable* dataRefPtr) {
    auto sourcedDataPtr = dynamic_cast<QuerySourceDataTable*>(dataRefPtr);
    CHECK(sourcedDataPtr);
    const auto arraycol = BaseScaleDomainRangeData::validateArrayColsFromDataRef(
        columnNames, sourcedDataPtr);
    return (arraycol.size() ? sourcedDataPtr->getTypedVectorData<T>(arraycol)
                            : sourcedDataPtr->getTypedVectorData<T>(columnNames));
  }

  virtual std::pair<bool, bool> _updateDataFromDataRef(
      const ScaleType type,
      const JSONLocation& data_loc,
      const QueryDataTableShPtr& dataRefPtr) final {
    auto tableType = dataRefPtr->getType();
    RUNTIME_EX_ASSERT(tableType == QueryDataTableType::EMBEDDED ||
                          tableType == QueryDataTableType::SOURCED,
                      RapidJSONUtils::getJsonParseErrorStr(
                          _ctx->getRenderSession(),
                          data_loc.getValueRef(),
                          "scale data references only support JSON-embedded or sourced "
                          "data tables currently."));

    auto columnNames = getFieldsFromDataRef(data_loc, _ctx, dataRefPtr);
    CHECK(columnNames.size());

    const auto prevSz = (_vectorPtr ? _vectorPtr->size() : 0);
    if (!_vectorPtr) {
      _vectorPtr = std::make_shared<std::vector<T>>();
    }
    if (tableType == QueryDataTableType::EMBEDDED) {
      if (type == ScaleType::LINEAR || type == ScaleType::QUANTIZE) {
        try {
          (*_vectorPtr) = _getDataFromEmbeddedDataRef(columnNames, dataRefPtr.get());
        } catch (std::exception& e) {
          THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
              _ctx->getRenderSession(), data_loc.getValueRef(), e.what()));
        }
      }
    } else {
      try {
        (*_vectorPtr) = _getDataFromSourcedDataRef(columnNames, dataRefPtr.get());
      } catch (std::exception& e) {
        THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getRenderSession(), data_loc.getValueRef(), e.what()));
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

  void _setItem(size_t idx, const JSONLocation& item_loc) {
    (*_vectorPtr)[idx] = getDataValueFromJSONObj(item_loc);
  }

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
    auto cb = std::bind(&ScaleDomainRangeData<T>::_widthHeightUpdateCB,
                        this,
                        std::placeholders::_1,
                        std::placeholders::_2);
    _propCbSubscriptionId = _ctx->subscribeToPropEvent(propName, cb);
  }

  void _unsubscribePropCB() {
    if (_propCbSubscriptionId) {
      _ctx->unsubscribeFromPropEvent(_propCbSubscriptionId);
      _propCbSubscriptionId = 0;
    }
  }

  void _setFromStringValue(const JSONLocation& str_loc, const ScaleType type) {
    bool isWidth = false, isHeight = false;
    CHECK(str_loc.isValid() && str_loc.isString());
    auto lowercase = makeLowerCase(str_loc.getString());
    if (isQuantitativeScale(type) &&
        ((isWidth = (lowercase == "width")) || (isHeight = (lowercase == "height")))) {
      T max = 0;
      if (isWidth) {
        max = static_cast<T>(_ctx->getWidth());
      } else {
        max = static_cast<T>(_ctx->getHeight());
      }
      _vectorPtr = std::make_shared<std::vector<T>>(std::initializer_list<T>{0, max});
      _setupWidthHeightPropCB(lowercase);
    } else {
      _unsubscribePropCB();
      if (type == ScaleType::ORDINAL && (lowercase == "symbol")) {
        _vectorPtr = std::make_shared<std::vector<T>>(
            static_cast<int>(SymbolShapeType::MAX_SHAPE_TYPE));
        for (int i = 0; i < static_cast<int>(SymbolShapeType::MAX_SHAPE_TYPE); ++i) {
          (*_vectorPtr)[i] = static_cast<T>(i);
        }
      } else {
        THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
            _ctx->getRenderSession(),
            str_loc.getValueRef(),
            "\"" + std::string(str_loc.getString()) + "\" for scale type " +
                to_string(type) + " is invalid."));
      }
    }
  }
};

/*
 * RGBA specializations
 */
template <>
double ScaleDomainRangeData<::GfxDriver::Colors::ColorRGBA>::getDifference(
    const double divisor) const;

template <>
::GfxDriver::Colors::ColorRGBA
ScaleDomainRangeData<::GfxDriver::Colors::ColorRGBA>::getDataValueFromJSONObj(
    const JSONLocation& json_loc);

template <>
std::pair<bool, bool>
ScaleDomainRangeData<::GfxDriver::Colors::ColorRGBA>::_updateDataFromDataRef(
    const ScaleType type,
    const JSONLocation& data_loc,
    const QueryDataTableShPtr& tablePtr);

template <>
void ScaleDomainRangeData<::GfxDriver::Colors::ColorRGBA>::_setFromStringValue(
    const JSONLocation& str_loc,
    const ScaleType type);
/*
 * HSL specializations
 */
template <>
double ScaleDomainRangeData<::GfxDriver::Colors::ColorHSL>::getDifference(
    const double divisor) const;

template <>
::GfxDriver::Colors::ColorHSL
ScaleDomainRangeData<::GfxDriver::Colors::ColorHSL>::getDataValueFromJSONObj(
    const JSONLocation& json_loc);

template <>
std::pair<bool, bool>
ScaleDomainRangeData<::GfxDriver::Colors::ColorHSL>::_updateDataFromDataRef(
    const ScaleType type,
    const JSONLocation& data_loc,
    const QueryDataTableShPtr& tablePtr);

template <>
void ScaleDomainRangeData<::GfxDriver::Colors::ColorHSL>::_setFromStringValue(
    const JSONLocation& str_loc,
    const ScaleType type);

/*
 * LAB specializations
 */
template <>
double ScaleDomainRangeData<::GfxDriver::Colors::ColorLAB>::getDifference(
    const double divisor) const;

template <>
::GfxDriver::Colors::ColorLAB
ScaleDomainRangeData<::GfxDriver::Colors::ColorLAB>::getDataValueFromJSONObj(
    const JSONLocation& json_loc);

template <>
std::pair<bool, bool>
ScaleDomainRangeData<::GfxDriver::Colors::ColorLAB>::_updateDataFromDataRef(
    const ScaleType type,
    const JSONLocation& data_loc,
    const QueryDataTableShPtr& tablePtr);

template <>
void ScaleDomainRangeData<::GfxDriver::Colors::ColorLAB>::_setFromStringValue(
    const JSONLocation& str_loc,
    const ScaleType type);

/*
 * HCL specializations
 */
template <>
double ScaleDomainRangeData<::GfxDriver::Colors::ColorHCL>::getDifference(
    const double divisor) const;

template <>
::GfxDriver::Colors::ColorHCL
ScaleDomainRangeData<::GfxDriver::Colors::ColorHCL>::getDataValueFromJSONObj(
    const JSONLocation& json_loc);

template <>
std::pair<bool, bool>
ScaleDomainRangeData<::GfxDriver::Colors::ColorHCL>::_updateDataFromDataRef(
    const ScaleType type,
    const JSONLocation& data_loc,
    const QueryDataTableShPtr& tablePtr);

template <>
void ScaleDomainRangeData<::GfxDriver::Colors::ColorHCL>::_setFromStringValue(
    const JSONLocation& str_loc,
    const ScaleType type);

/*
 * string specializations
 */
template <>
double ScaleDomainRangeData<std::string>::getDifference(const double divisor) const;

template <>
std::string ScaleDomainRangeData<std::string>::getDataValueFromJSONObj(
    const JSONLocation& json_loc);

template <>
std::vector<std::string> ScaleDomainRangeData<std::string>::_getDataFromEmbeddedDataRef(
    const std::vector<std::string>& columnNames,
    BaseQueryDataTable* dataRefPtr);

template <>
std::vector<std::string> ScaleDomainRangeData<std::string>::_getDataFromSourcedDataRef(
    const std::vector<std::string>& columnNames,
    BaseQueryDataTable* dataRefPtr);

template <>
void ScaleDomainRangeData<std::string>::_setFromStringValue(const JSONLocation& str_loc,
                                                            const ScaleType type);

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_SCALEDOMAINRANGEDATA_H_
