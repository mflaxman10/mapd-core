#ifndef QUERYRENDERER_SCALES_SCALEDOMAINRANGEDATA_H_
#define QUERYRENDERER_SCALES_SCALEDOMAINRANGEDATA_H_

#include "BaseScaleDomainRangeData.h"
#include "Types.h"
#include "Utils.h"

#include "../Data/QueryDataTable.h"
#include "../Data/QueryPolyDataTable.h"
#include "../Data/QuerySourceDataTable.h"
#include "../Data/Types.h"
#include "../Marks/Enums.h"
#include "../QueryRendererContext.h"
#include "../Types.h"
#include "../Utils/NumericUtils.h"
#include "../Utils/StringUtils.h"

#include "GfxDriver/TypeGLSL.h"

#include <vector>

#include "rapidjson/document.h"
#include "rapidjson/pointer.h"

namespace QueryRenderer {

template <typename T>
class ScaleDomainRangeData : public BaseScaleDomainRangeData {
 public:
  ScaleDomainRangeData(QueryRendererContext& ctx,
                       const bool isDomain,
                       const std::string& name,
                       const QueryDataType dataType,
                       const bool useString = false)
      : BaseScaleDomainRangeData(ctx, isDomain, name, dataType, useString)
      , _cachedTypeGLSL(nullptr)
      , _propCbSubscriptionId(0) {}

  ScaleDomainRangeData(QueryRendererContext& ctx,
                       const bool isDomain,
                       const std::string& name,
                       const QueryDataType dataType,
                       size_t size,
                       bool useString = false)
      : BaseScaleDomainRangeData(ctx, isDomain, name, dataType, useString)
      , _dataVector(size)
      , _cachedTypeGLSL(nullptr)
      , _propCbSubscriptionId(0) {}

  ~ScaleDomainRangeData() override {
    _unsubscribePropCB();
    _unsubscribeFromDataEvent();
  }

  ScaleDRChangedFlags initializeFromJSONObj(const JSONLocation& json_loc,
                                            const ScaleType type,
                                            ValidateFuncT<T> validateValFunc) {
    ScaleDRChangedFlags changed_flags = ScaleDRChangedFlags::kNone;
    bool isObject = false;
    bool isString = false;
    QueryDataTableShPtr tablePtr;

    const auto domainrange_loc = json_loc.getMember(_name);
    RUNTIME_EX_ASSERT(
        domainrange_loc.isValid(),
        RapidJSONUtils::createJsonParseError(
            json_loc, "scale objects must have a \"" + _name + "\" property."));

    if (!_ctx.isJSONCacheUpToDate(_jsonPath, domainrange_loc)) {
      updateJSONPath(json_loc.getPathRef(), true);
      if (_useString) {
        RUNTIME_EX_ASSERT(((isObject = domainrange_loc.isObject()) ||
                           (isString = domainrange_loc.isString()) ||
                           (domainrange_loc.isArray() && domainrange_loc.size())),
                          RapidJSONUtils::createJsonParseError(
                              domainrange_loc,
                              "Invalid type. Must be an object, string, or an array with "
                              "at least 1 element."));
      } else {
        RUNTIME_EX_ASSERT(
            ((isObject = domainrange_loc.isObject()) ||
             (domainrange_loc.isArray() && domainrange_loc.size())),
            RapidJSONUtils::createJsonParseError(
                domainrange_loc,
                "Invalid type. Must be an object or an array with at least 1 element."));
      }

      if (!isString) {
        _unsubscribePropCB();
      }

      const auto prevSz = _dataVector.size();

      _validateValFunc = validateValFunc;
      if (isObject) {
        RUNTIME_EX_ASSERT(
            _isDomain,
            RapidJSONUtils::createJsonParseError(
                domainrange_loc, "Data references currently only supported by domains"));

        const auto data_loc = domainrange_loc.getMember(JSONSchema_v1::Scales::kDataProp);
        RUNTIME_EX_ASSERT(data_loc.isValid() && data_loc.isString(),
                          RapidJSONUtils::createJsonParseError(
                              (data_loc.isValid() ? data_loc : domainrange_loc),
                              "scale data reference must have a \"" +
                                  std::string(JSONSchema_v1::Scales::kDataProp) +
                                  "\" property and it must be a string."));
        tablePtr = _ctx.getDataTable(data_loc.getString());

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
          _dataVector.resize(domainrange_loc.size());
          _dataVector.shrink_to_fit();

          // gather all the items
          for (size_t i = 0; i < domainrange_loc.size(); ++i) {
            const auto domainrange_item_loc = domainrange_loc[i];
            _dataVector[i] = getDataValueFromJSONObj(domainrange_item_loc);
            if (_validateValFunc) {
              _validateValFunc(domainrange_item_loc, _dataVector[i]);
            }
          }
        }
      }

      const auto newSz = _dataVector.size();

      // only need to regenerate the shader if the size of the
      // scale data changed, but we need to update any coerced
      // values if the scale's values changed, which means
      // we need to distinguish between when the size of the
      // data changed vs only the values changed.
      changed_flags =
          _isDomain ? ScaleDRChangedFlags::kDomainVals : ScaleDRChangedFlags::kRangeVals;
      if (prevSz != newSz) {
        changed_flags |= _isDomain ? ScaleDRChangedFlags::kDomainSize
                                   : ScaleDRChangedFlags::kRangeSize;
      }
    } else {
      updateJSONPath(json_loc.getPathRef(), false);
    }

    return static_cast<ScaleDRChangedFlags>(changed_flags);
  }

  uint32_t size() const override { return static_cast<uint32_t>(_dataVector.size()); }

  double getDifference(const double divisor = 1) const {
    uint32_t sz = size();
    RUNTIME_EX_ASSERT(sz > 0, "Cannot get difference from an empty domain/range.");
    return double(_dataVector[sz - 1] - _dataVector[0]) / divisor;
  }

  std::vector<T>& getVectorDataRef() { return _dataVector; }

  std::vector<T> getVectorData(
      std::function<T(const T&)> domainValConvert = nullptr) const {
    auto rtn = _dataVector;
    if (domainValConvert) {
      std::transform(rtn.begin(), rtn.end(), rtn.begin(), domainValConvert);
    }
    return rtn;
  }

  rapidjson::Value toJSON(rapidjson::Document::AllocatorType& allocator) const final {
    rapidjson::Value arrval(rapidjson::kArrayType);
    for (const auto& val : _dataVector) {
      arrval.PushBack(RapidJSONUtils::valToJSON(val, allocator), allocator);
    }
    return arrval;
  }

  static T getNullValue() { return ::QueryRenderer::getNullValue<T>(); }

  const ::GfxDriver::TypeGLSLShPtr& getTypeGLSL() override {
    if (!_cachedTypeGLSL) {
      _cachedTypeGLSL = TypeToQueryDataTypeSelector<T>::getTypeGLSLPtr();
    }
    return _cachedTypeGLSL;
  }

  inline const std::type_info& getTypeInfo() const override { return typeid(T); }

  static T getDataValueFromJSONObj(const JSONLocation& json_loc) {
    CHECK(json_loc.isValid()) << RapidJSONUtils::getPointerPath(json_loc.getPathRef());
    return RapidJSONUtils::getNumValFromJSONObj<T>(json_loc);
  }

  operator std::string() const override {
    return "ScaleDomainRangeData<" + std::string(typeid(T).name()) + ">(" + _name + ")";
  }

 private:
  std::vector<T> _dataVector;
  ::GfxDriver::TypeGLSLShPtr _cachedTypeGLSL;
  PropUpdateCallbackId _propCbSubscriptionId;
  ValidateFuncT<T> _validateValFunc;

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

  std::pair<bool, bool> _updateDataFromDataRef(
      const ScaleType type,
      const JSONLocation& data_loc,
      const QueryDataTableShPtr& dataRefPtr) final {
    auto tableType = dataRefPtr->getType();
    RUNTIME_EX_ASSERT(tableType == QueryDataTableType::EMBEDDED ||
                          tableType == QueryDataTableType::SOURCED,
                      RapidJSONUtils::createJsonParseError(
                          data_loc,
                          "scale data references only support JSON-embedded or sourced "
                          "data tables currently."));

    auto columnNames = getFieldsFromDataRef(data_loc, _ctx, dataRefPtr);
    CHECK(columnNames.size());

    const auto prevSz = _dataVector.size();
    // TODO(scb): replace with
    if (tableType == QueryDataTableType::EMBEDDED) {
      // TODO(scb): replace explicit scale type checks with supports / capabilities flags
      if (type == ScaleType::kLinear || type == ScaleType::kQuantize) {
        try {
          _dataVector = _getDataFromEmbeddedDataRef(columnNames, dataRefPtr.get());
        } catch (std::exception& e) {
          THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(data_loc, e.what()));
        }
      }  // TODO(scb): else??
    } else {
      try {
        _dataVector = _getDataFromSourcedDataRef(columnNames, dataRefPtr.get());
      } catch (GfxDriver::OutOfGpuMemoryError& e) {
        // propogate OOM errors
        THROW_RUNTIME_EX(std::make_exception_ptr(e));
      } catch (std::exception& e) {
        THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(data_loc, e.what()));
      }
    }
    if (_validateValFunc) {
      for (const auto& val : _dataVector) {
        _validateValFunc(data_loc, val);
      }
    }
    return std::make_pair(_dataVector.size() != prevSz, true);
  }

  void _widthHeightUpdateCB(const size_t newval, const size_t oldval) {
    CHECK(_dataVector.size() == 2);
    _dataVector[0] = T(0);
    _dataVector[1] = static_cast<T>(newval);
    if (_validateValFunc) {
      const JSONLocation tmp_loc = getJSONLocation();
      _validateValFunc(tmp_loc, _dataVector[0]);
      _validateValFunc(tmp_loc, _dataVector[1]);
    }
  }

  void _setupWidthHeightPropCB(const std::string& propName) {
    // setup callbacks for width/height updates
    auto cb = std::bind(&ScaleDomainRangeData<T>::_widthHeightUpdateCB,
                        this,
                        std::placeholders::_1,
                        std::placeholders::_2);
    _propCbSubscriptionId = _ctx.subscribeToPropEvent(propName, cb);
  }

  void _unsubscribePropCB() {
    if (_propCbSubscriptionId) {
      _ctx.unsubscribeFromPropEvent(_propCbSubscriptionId);
      _propCbSubscriptionId = 0;
    }
  }

  // TODO(scb): Having scale implementations specifics here seems incorrect. This could
  // probably be better better handled using a policy class, since the Scale
  // implementation owns the DomainRangeData instantiation.
  void _setFromStringValue(const JSONLocation& str_loc, const ScaleType type) {
    bool isWidth = false, isHeight = false;
    CHECK(str_loc.isValid() && str_loc.isString());
    auto lowercase = makeLowerCase(str_loc.getString());
    if (isQuantitativeScale(type) &&
        ((isWidth = (lowercase == "width")) || (isHeight = (lowercase == "height")))) {
      T max = 0;
      if (isWidth) {
        max = static_cast<T>(_ctx.getWidth());
      } else {
        max = static_cast<T>(_ctx.getHeight());
      }
      _dataVector = std::vector<T>{0, max};
      _setupWidthHeightPropCB(lowercase);
    } else {
      _unsubscribePropCB();
      if (type == ScaleType::kOrdinal && (lowercase == "symbol")) {
        _dataVector = std::vector<T>(static_cast<int>(SymbolShapeType::MAX_SHAPE_TYPE));
        for (int i = 0; i < static_cast<int>(SymbolShapeType::MAX_SHAPE_TYPE); ++i) {
          _dataVector[i] = static_cast<T>(i);
        }
      } else {
        THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
            str_loc,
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
double ScaleDomainRangeData<::GfxDriver::ColorRGBA>::getDifference(
    const double divisor) const;

template <>
::GfxDriver::ColorRGBA
ScaleDomainRangeData<::GfxDriver::ColorRGBA>::getDataValueFromJSONObj(
    const JSONLocation& json_loc);

template <>
std::pair<bool, bool>
ScaleDomainRangeData<::GfxDriver::ColorRGBA>::_updateDataFromDataRef(
    const ScaleType type,
    const JSONLocation& data_loc,
    const QueryDataTableShPtr& tablePtr);

template <>
void ScaleDomainRangeData<::GfxDriver::ColorRGBA>::_setFromStringValue(
    const JSONLocation& str_loc,
    const ScaleType type);
/*
 * HSL specializations
 */
template <>
double ScaleDomainRangeData<::GfxDriver::ColorHSL>::getDifference(
    const double divisor) const;

template <>
::GfxDriver::ColorHSL
ScaleDomainRangeData<::GfxDriver::ColorHSL>::getDataValueFromJSONObj(
    const JSONLocation& json_loc);

template <>
std::pair<bool, bool> ScaleDomainRangeData<::GfxDriver::ColorHSL>::_updateDataFromDataRef(
    const ScaleType type,
    const JSONLocation& data_loc,
    const QueryDataTableShPtr& tablePtr);

template <>
void ScaleDomainRangeData<::GfxDriver::ColorHSL>::_setFromStringValue(
    const JSONLocation& str_loc,
    const ScaleType type);

/*
 * LAB specializations
 */
template <>
double ScaleDomainRangeData<::GfxDriver::ColorLAB>::getDifference(
    const double divisor) const;

template <>
::GfxDriver::ColorLAB
ScaleDomainRangeData<::GfxDriver::ColorLAB>::getDataValueFromJSONObj(
    const JSONLocation& json_loc);

template <>
std::pair<bool, bool> ScaleDomainRangeData<::GfxDriver::ColorLAB>::_updateDataFromDataRef(
    const ScaleType type,
    const JSONLocation& data_loc,
    const QueryDataTableShPtr& tablePtr);

template <>
void ScaleDomainRangeData<::GfxDriver::ColorLAB>::_setFromStringValue(
    const JSONLocation& str_loc,
    const ScaleType type);

/*
 * HCL specializations
 */
template <>
double ScaleDomainRangeData<::GfxDriver::ColorHCL>::getDifference(
    const double divisor) const;

template <>
::GfxDriver::ColorHCL
ScaleDomainRangeData<::GfxDriver::ColorHCL>::getDataValueFromJSONObj(
    const JSONLocation& json_loc);

template <>
std::pair<bool, bool> ScaleDomainRangeData<::GfxDriver::ColorHCL>::_updateDataFromDataRef(
    const ScaleType type,
    const JSONLocation& data_loc,
    const QueryDataTableShPtr& tablePtr);

template <>
void ScaleDomainRangeData<::GfxDriver::ColorHCL>::_setFromStringValue(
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

/*
 * unsigned int specializations
 */

/*
 * int specializations
 */

/*
 * float specializations
 */

/*
 * double specializations
 */

/*
 * int64_t specializations
 */

/*
 * uint64_t specializations
 */

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_SCALEDOMAINRANGEDATA_H_
