#include "ScaleDomainRangeData.h"
#include <GfxDriver/Colors/ColorUnion.h>
#include "Scale.h"

namespace QueryRenderer {

using ::GfxDriver::Colors::ColorHCL;
using ::GfxDriver::Colors::ColorHSL;
using ::GfxDriver::Colors::ColorLAB;
using ::GfxDriver::Colors::ColorRGBA;
using ::GfxDriver::Colors::ColorUnion;
using ::GfxDriver::GL::TypeGLShPtr;

void BaseScaleDomainRangeData::_subscribeToDataEvent(
    const QueryDataTableShPtr& dataRefPtr) {
  // setup callbacks for data updates
  CHECK(_prntScale);
  CHECK_EQ(_dataRefSubscriptionId, 0);
  auto dataJSONPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(dataRefPtr);
  CHECK(dataJSONPtr);
  auto cb = std::bind(&BaseScaleDomainRangeData::_dataRefUpdateCB,
                      this,
                      std::placeholders::_1,
                      std::placeholders::_2);
  _dataRefSubscriptionId = _ctx->subscribeToRefEvent(RefEventType::ALL, dataJSONPtr, cb);
  _dataRefPtr = dataRefPtr;
}

void BaseScaleDomainRangeData::_unsubscribeFromDataEvent() {
  if (_dataRefPtr && _dataRefSubscriptionId) {
    CHECK(_prntScale);
    auto dataJSONPtr = std::dynamic_pointer_cast<BaseQueryDataTableJSON>(_dataRefPtr);
    CHECK(dataJSONPtr);
    _ctx->unsubscribeFromRefEvent(RefEventType::ALL, dataJSONPtr, _dataRefSubscriptionId);
    _dataRefSubscriptionId = 0;
  }
}

void BaseScaleDomainRangeData::_dataRefUpdateCB(RefEventType refEventType,
                                                const RefObjShPtr& refObjPtr) {
  CHECK(_prntScale);
  auto dataPtr = std::dynamic_pointer_cast<BaseQueryDataTable>(refObjPtr);
  CHECK(dataPtr);
  switch (refEventType) {
    case RefEventType::UPDATE:
      CHECK(dataPtr == _dataRefPtr);
    // pass thru to the REPLACE code
    case RefEventType::REPLACE: {
      if (_justUpdated) {
        return;
      }
      CHECK(_ctx);
      const auto dataobj_loc = _ctx->getJSONObj(_jsonPath);
      CHECK(dataobj_loc.isValid())
          << RapidJSONUtils::getPointerPath(dataobj_loc.getPathRef());
      bool sizeChanged, valsChanged;
      std::tie(sizeChanged, valsChanged) =
          _updateDataFromDataRef(_prntScale->getType(), dataobj_loc, dataPtr);
      if (sizeChanged) {
        if (isDomain()) {
          _prntScale->setDomainSizeChanged();
        } else {
          _prntScale->setRangeSizeChanged();
        }
        // validate the change in the domain/range sizes
        _prntScale->validateDomainRangeSizes();
      }
      if (valsChanged) {
        if (isDomain()) {
          _prntScale->setDomainValsChanged();
        } else {
          _prntScale->setRangeValsChanged();
        }

        // NOTE: not doing a vals changed validation here as that is currently being done
        // in the above _updateDataFromDataRef() call
      }
      _ctx->fireRefEvent(RefEventType::UPDATE, _prntScale);
    } break;
    case RefEventType::REMOVE:
      THROW_RUNTIME_EX(
          std::string(*this) + ": Error, data table " + refObjPtr->getName() +
          " has been removed but is still being referenced by this scale domain/range.")
      break;
    case RefEventType::ALL:
      CHECK(false);
      break;
  }
}

/*
 * RGBA specializations
 */
template <>
double ScaleDomainRangeData<ColorRGBA>::getDifference(const double divisor) const {
  THROW_RUNTIME_EX(
      "Mathematical operations on color objects aren't currently supported.");
  return 0.0;
}

template <>
ColorRGBA ScaleDomainRangeData<ColorRGBA>::getDataValueFromJSONObj(
    const JSONLocation& json_loc) {
  CHECK(json_loc.isValid()) << RapidJSONUtils::getPointerPath(json_loc.getPathRef());
  return ColorRGBA(ColorUnion(json_loc.getString()));
}

template <>
std::pair<bool, bool> ScaleDomainRangeData<ColorRGBA>::_updateDataFromDataRef(
    const ScaleType type,
    const JSONLocation& data_loc,
    const QueryDataTableShPtr& tablePtr) {
  THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
      _ctx->getRenderSession(),
      data_loc.getValueRef(),
      "Color domain/ranges do not currently support data references."));
  return std::make_pair(false, false);
}

template <>
void ScaleDomainRangeData<ColorRGBA>::_setFromStringValue(const JSONLocation& str_loc,
                                                          ScaleType type) {
  CHECK(false) << RapidJSONUtils::getPointerPath(str_loc.getPathRef());
}

/*
 * HSL specializations
 */
template <>
double ScaleDomainRangeData<ColorHSL>::getDifference(const double divisor) const {
  THROW_RUNTIME_EX(
      "Mathematical operations on color objects aren't currently supported.");
  return 0.0;
}

template <>
ColorHSL ScaleDomainRangeData<ColorHSL>::getDataValueFromJSONObj(
    const JSONLocation& json_loc) {
  CHECK(json_loc.isValid()) << RapidJSONUtils::getPointerPath(json_loc.getPathRef());
  return ColorHSL(ColorUnion(json_loc.getString()));
}

template <>
std::pair<bool, bool> ScaleDomainRangeData<ColorHSL>::_updateDataFromDataRef(
    const ScaleType type,
    const JSONLocation& json_loc,
    const QueryDataTableShPtr& tablePtr) {
  THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
      _ctx->getRenderSession(),
      json_loc.getValueRef(),
      "Color domain/ranges do not currently support data references."));
  return std::make_pair(false, false);
}

template <>
void ScaleDomainRangeData<ColorHSL>::_setFromStringValue(const JSONLocation& str_loc,
                                                         ScaleType type) {
  CHECK(false) << RapidJSONUtils::getPointerPath(str_loc.getPathRef());
}

/*
 * LAB specializations
 */
template <>
double ScaleDomainRangeData<ColorLAB>::getDifference(const double divisor) const {
  THROW_RUNTIME_EX(
      "Mathematical operations on color objects aren't currently supported.");
  return 0.0;
}

template <>
ColorLAB ScaleDomainRangeData<ColorLAB>::getDataValueFromJSONObj(
    const JSONLocation& json_loc) {
  CHECK(json_loc.isValid()) << RapidJSONUtils::getPointerPath(json_loc.getPathRef());
  return ColorLAB(ColorUnion(json_loc.getString()));
}

template <>
std::pair<bool, bool> ScaleDomainRangeData<ColorLAB>::_updateDataFromDataRef(
    const ScaleType type,
    const JSONLocation& data_loc,
    const QueryDataTableShPtr& tablePtr) {
  THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
      _ctx->getRenderSession(),
      data_loc.getValueRef(),
      "Color domain/ranges do not currently support data references."));
  return std::make_pair(false, false);
}

template <>
void ScaleDomainRangeData<ColorLAB>::_setFromStringValue(const JSONLocation& str_loc,
                                                         ScaleType type) {
  CHECK(false) << RapidJSONUtils::getPointerPath(str_loc.getPathRef());
}

/*
 * HCL specializations
 */
template <>
double ScaleDomainRangeData<ColorHCL>::getDifference(const double divisor) const {
  THROW_RUNTIME_EX(
      "Mathematical operations on color objects aren't currently supported.");
  return 0.0;
}

template <>
ColorHCL ScaleDomainRangeData<ColorHCL>::getDataValueFromJSONObj(
    const JSONLocation& json_loc) {
  CHECK(json_loc.isValid()) << RapidJSONUtils::getPointerPath(json_loc.getPathRef());
  return ColorHCL(ColorUnion(json_loc.getString()));
}

template <>
std::pair<bool, bool> ScaleDomainRangeData<ColorHCL>::_updateDataFromDataRef(
    const ScaleType type,
    const JSONLocation& data_loc,
    const QueryDataTableShPtr& tablePtr) {
  THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
      _ctx->getRenderSession(),
      data_loc.getValueRef(),
      "Color domain/ranges do not currently support data references."));
  return std::make_pair(false, false);
}

template <>
void ScaleDomainRangeData<ColorHCL>::_setFromStringValue(const JSONLocation& str_loc,
                                                         ScaleType type) {
  CHECK(false) << RapidJSONUtils::getPointerPath(str_loc.getPathRef());
}

/*
 * string specializations
 */

template <>
double ScaleDomainRangeData<std::string>::getDifference(const double divisor) const {
  THROW_RUNTIME_EX("Cannot run mathematical operations on string objects.");
  return 0.0;
}

template <>
std::string ScaleDomainRangeData<std::string>::getDataValueFromJSONObj(
    const JSONLocation& json_loc) {
  CHECK(json_loc.isValid()) << RapidJSONUtils::getPointerPath(json_loc.getPathRef());
  return json_loc.getString();
}

template <>
std::vector<std::string> ScaleDomainRangeData<std::string>::_getDataFromEmbeddedDataRef(
    const std::vector<std::string>& columnNames,
    BaseQueryDataTable* dataRefPtr) {
  throw std::runtime_error(
      "String domain/ranges do not support embedded data references");
  return {};
}

template <>
std::vector<std::string> ScaleDomainRangeData<std::string>::_getDataFromSourcedDataRef(
    const std::vector<std::string>& columnNames,
    BaseQueryDataTable* dataRefPtr) {
  auto sourcedDataPtr = dynamic_cast<QuerySourceDataTable*>(dataRefPtr);
  CHECK(sourcedDataPtr);
  const auto arraycol =
      BaseScaleDomainRangeData::validateArrayColsFromDataRef(columnNames, sourcedDataPtr);
  if (!arraycol.size()) {
    throw std::runtime_error("The output \"" + columnNames[0] +
                             "\" from source data table \"" + sourcedDataPtr->getName() +
                             "\" is not an array output. String domain/ranges can only "
                             "reference outputs that result in string arrays.");
  }
  return sourcedDataPtr->getTypedVectorData<std::string>(arraycol);
}

template <>
void ScaleDomainRangeData<std::string>::_setFromStringValue(const JSONLocation& str_loc,
                                                            ScaleType type) {
  CHECK(false) << RapidJSONUtils::getPointerPath(str_loc.getPathRef());
}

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
