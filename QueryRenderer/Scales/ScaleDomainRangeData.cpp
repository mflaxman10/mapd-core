#include "ScaleDomainRangeData.h"
#include "Scale.h"
#include <Rendering/Colors/ColorUnion.h>

namespace QueryRenderer {

using ::Rendering::GL::TypeGLShPtr;
using ::Rendering::Colors::ColorRGBA;
using ::Rendering::Colors::ColorHSL;
using ::Rendering::Colors::ColorLAB;
using ::Rendering::Colors::ColorHCL;
using ::Rendering::Colors::ColorUnion;

/*
 * RGBA specializations
 */
template <>
double ScaleDomainRangeData<ColorRGBA>::getDifference(const double divisor) const {
  THROW_RUNTIME_EX("Mathematical operations on color objects aren't currently supported.");
}

template <>
ColorRGBA ScaleDomainRangeData<ColorRGBA>::getDataValueFromJSONObj(const rapidjson::Value& obj) {
  return ColorRGBA(ColorUnion(obj.GetString()));
}

template <>
void ScaleDomainRangeData<ColorRGBA>::_updateFromDataObj(const ScaleType type,
                                                         const rapidjson::Value& dataObj,
                                                         const QueryDataTableShPtr& tablePtr) {
  THROW_RUNTIME_EX(
      RapidJSONUtils::getJsonParseErrorStr("Color domain/ranges do not currently support data references."));
}

template <>
void ScaleDomainRangeData<ColorRGBA>::_setFromStringValue(const std::string& strVal, ScaleType type) {
  THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr("string value \"" + strVal + "\" for scale type " +
                                                        to_string(type) + " RGBA color domain/range is invalid."));
}

template <>
void ScaleDomainRangeData<ColorRGBA>::_updateVectorDataByType(TDataColumn<ColorRGBA>* dataColumnPtr, ScaleType type) {
  if (type == ScaleType::LINEAR) {
    THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
        "getting the extrema of RGBA colors in the domain/range is unsupported for scale type" + to_string(type) +
        "."));
  }
}

/*
 * HSL specializations
 */
template <>
double ScaleDomainRangeData<ColorHSL>::getDifference(const double divisor) const {
  THROW_RUNTIME_EX("Mathematical operations on color objects aren't currently supported.");
}

template <>
ColorHSL ScaleDomainRangeData<ColorHSL>::getDataValueFromJSONObj(const rapidjson::Value& obj) {
  return ColorHSL(ColorUnion(obj.GetString()));
}

template <>
void ScaleDomainRangeData<ColorHSL>::_updateFromDataObj(const ScaleType type,
                                                        const rapidjson::Value& dataObj,
                                                        const QueryDataTableShPtr& tablePtr) {
  THROW_RUNTIME_EX(
      RapidJSONUtils::getJsonParseErrorStr("Color domain/ranges do not currently support data references."));
}

template <>
void ScaleDomainRangeData<ColorHSL>::_setFromStringValue(const std::string& strVal, ScaleType type) {
  THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr("string value \"" + strVal + "\" for scale type " +
                                                        to_string(type) + " HSL color domain/range is invalid."));
}

template <>
void ScaleDomainRangeData<ColorHSL>::_updateVectorDataByType(TDataColumn<ColorHSL>* dataColumnPtr, ScaleType type) {
  if (type == ScaleType::LINEAR) {
    THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
        "getting the extrema of HSL colors in the domain/range is unsupported for scale type" + to_string(type) + "."));
  }
}

/*
 * LAB specializations
 */
template <>
double ScaleDomainRangeData<ColorLAB>::getDifference(const double divisor) const {
  THROW_RUNTIME_EX("Mathematical operations on color objects aren't currently supported.");
}

template <>
ColorLAB ScaleDomainRangeData<ColorLAB>::getDataValueFromJSONObj(const rapidjson::Value& obj) {
  return ColorLAB(ColorUnion(obj.GetString()));
}

template <>
void ScaleDomainRangeData<ColorLAB>::_updateFromDataObj(const ScaleType type,
                                                        const rapidjson::Value& dataObj,
                                                        const QueryDataTableShPtr& tablePtr) {
  THROW_RUNTIME_EX(
      RapidJSONUtils::getJsonParseErrorStr("Color domain/ranges do not currently support data references."));
}

template <>
void ScaleDomainRangeData<ColorLAB>::_setFromStringValue(const std::string& strVal, ScaleType type) {
  THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr("string value \"" + strVal + "\" for scale type " +
                                                        to_string(type) + " LAB color domain/range is invalid."));
}

template <>
void ScaleDomainRangeData<ColorLAB>::_updateVectorDataByType(TDataColumn<ColorLAB>* dataColumnPtr, ScaleType type) {
  if (type == ScaleType::LINEAR) {
    THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
        "getting the extrema of LAB colors in the domain/range is unsupported for scale type" + to_string(type) + "."));
  }
}

/*
 * HCL specializations
 */
template <>
double ScaleDomainRangeData<ColorHCL>::getDifference(const double divisor) const {
  THROW_RUNTIME_EX("Mathematical operations on color objects aren't currently supported.");
}

template <>
ColorHCL ScaleDomainRangeData<ColorHCL>::getDataValueFromJSONObj(const rapidjson::Value& obj) {
  return ColorHCL(ColorUnion(obj.GetString()));
}

template <>
void ScaleDomainRangeData<ColorHCL>::_updateFromDataObj(const ScaleType type,
                                                        const rapidjson::Value& dataObj,
                                                        const QueryDataTableShPtr& tablePtr) {
  THROW_RUNTIME_EX(
      RapidJSONUtils::getJsonParseErrorStr("Color domain/ranges do not currently support data references."));
}

template <>
void ScaleDomainRangeData<ColorHCL>::_setFromStringValue(const std::string& strVal, ScaleType type) {
  THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr("string value \"" + strVal + "\" for scale type " +
                                                        to_string(type) + " HCL color domain/range is invalid."));
}

template <>
void ScaleDomainRangeData<ColorHCL>::_updateVectorDataByType(TDataColumn<ColorHCL>* dataColumnPtr, ScaleType type) {
  if (type == ScaleType::LINEAR) {
    THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
        "getting the extrema of HCL colors in the domain/range is unsupported for scale type" + to_string(type) + "."));
  }
}

/*
 * string specializations
 */

template <>
double ScaleDomainRangeData<std::string>::getDifference(const double divisor) const {
  THROW_RUNTIME_EX("Cannot run mathematical operations on string objects.");
}

template <>
std::string ScaleDomainRangeData<std::string>::getDataValueFromJSONObj(const rapidjson::Value& obj) {
  return obj.GetString();
}

template <>
void ScaleDomainRangeData<std::string>::_updateFromDataObj(const ScaleType type,
                                                           const rapidjson::Value& dataObj,
                                                           const QueryDataTableShPtr& tablePtr) {
  THROW_RUNTIME_EX(
      RapidJSONUtils::getJsonParseErrorStr("String domain/ranges currently do not support data references"));
}

template <>
void ScaleDomainRangeData<std::string>::_setFromStringValue(const std::string& strVal, ScaleType type) {
  THROW_RUNTIME_EX(
      RapidJSONUtils::getJsonParseErrorStr("string value \"" + strVal + "\" for scale type " + to_string(type) +
                                           " for string domain/range is invalid. It must be an array of strings."));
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
