#ifndef QUERYRENDERER_SCALES_UTILS_H_
#define QUERYRENDERER_SCALES_UTILS_H_

#include "../Data/Types.h"
#include "../Types.h"
#include "Types.h"
#include "rapidjson/document.h"
#include "rapidjson/pointer.h"

#include <Rendering/Colors/Types.h>
#include <Rendering/RenderError.h>

#include <boost/any.hpp>
#include "../Utils/RapidJSONUtils.h"

namespace QueryRenderer {

std::vector<std::string> getFieldsFromDataRef(const rapidjson::Value& obj,
                                              const QueryRendererContextShPtr& ctx,
                                              const QueryDataTableShPtr& tablePtr);

std::string getScaleNameFromJSONObj(const rapidjson::Value& obj);
ScaleType getScaleTypeFromJSONObj(const rapidjson::Value& obj);
QueryDataType getScaleDomainDataTypeFromJSONObj(const rapidjson::Value& obj,
                                                const QueryRendererContextShPtr& ctx,
                                                const ScaleType scaleType);
QueryDataType getScaleRangeDataTypeFromJSONObj(const rapidjson::Value& obj,
                                               const QueryRendererContextShPtr& ctx,
                                               const ScaleType scaleType);
std::pair<::Rendering::Colors::ColorType, ScaleInterpType>
getScaleRangeColorTypeFromJSONObj(const rapidjson::Value& obj);

ScaleShPtr createScale(const rapidjson::Value& obj,
                       const rapidjson::Pointer& objPath,
                       const QueryRendererContextShPtr& ctx,
                       const std::string& name = "",
                       // TODO(croot): expose default as a constant somewhere
                       ScaleType type = ScaleType::UNDEFINED);

bool isScaleDomainCompatible(const ScaleType scaleType, const QueryDataType domainType);
bool isScaleRangeCompatible(const ScaleType scaleType, const QueryDataType rangeType);
bool areTypesCompatible(const QueryDataType srcType, const QueryDataType inType);
bool areTypesCompatible(const std::type_info& srcType, const std::type_info& inType);

QueryDataType convertTypeIdToDataType(const std::type_info& srcTypeId);

template <>
Rendering::Colors::ColorRGBA convertType(const QueryDataType type,
                                         const boost::any& value);

template <>
Rendering::Colors::ColorHSL convertType(const QueryDataType type,
                                        const boost::any& value);

template <>
Rendering::Colors::ColorLAB convertType(const QueryDataType type,
                                        const boost::any& value);

template <>
Rendering::Colors::ColorHCL convertType(const QueryDataType type,
                                        const boost::any& value);

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_UTILS_H_
