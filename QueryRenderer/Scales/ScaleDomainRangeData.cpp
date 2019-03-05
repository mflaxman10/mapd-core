#include "ScaleDomainRangeData.h"

#include <GfxDriver/Colors/ColorUnion.h>

using ::GfxDriver::ColorHCL;
using ::GfxDriver::ColorHSL;
using ::GfxDriver::ColorLAB;
using ::GfxDriver::ColorRGBA;
using ::GfxDriver::ColorUnion;
using ::GfxDriver::GL::TypeGLShPtr;

namespace QueryRenderer {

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
  THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
      data_loc, "Color domain/ranges do not currently support data references."));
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
  THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
      json_loc, "Color domain/ranges do not currently support data references."));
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
  THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
      data_loc, "Color domain/ranges do not currently support data references."));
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
  THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
      data_loc, "Color domain/ranges do not currently support data references."));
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

}  // namespace QueryRenderer
