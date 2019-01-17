#ifndef QUERYRENDERER_SCALES_UTILS_H_
#define QUERYRENDERER_SCALES_UTILS_H_

#include "../Data/Types.h"
#include "../Types.h"
#include "Types.h"
#include "rapidjson/document.h"
#include "rapidjson/pointer.h"

#include <GfxDriver/Colors/Types.h>
#include <GfxDriver/RenderError.h>

#include <boost/any.hpp>
#include "../Utils/RapidJSONUtils.h"

namespace QueryRenderer {

namespace JSONSchema_v1 {
namespace Scales {
constexpr char kNameProp[] = "name";
constexpr char kTypeProp[] = "type";
constexpr char kDomainProp[] = "domain";
constexpr char kRangeProp[] = "range";
constexpr char kDataProp[] = "data";
constexpr char kDefaultProp[] = "default";
constexpr char kNullValueProp[] = "nullValue";
constexpr char kClampProp[] = "clamp";
constexpr char kExponentProp[] = "exponent";
constexpr char kAccumulatorProp[] = "accumulator";
constexpr char kDensityMinProp[] = "minDensityCnt";
constexpr char kDensityMaxProp[] = "maxDensityCnt";
constexpr char kPctCatProp[] = "pctCategory";
constexpr char kPctCatMarginProp[] = "pctCategoryMargin";
constexpr char kFieldProp[] = "field";
constexpr char kFieldsProp[] = "fields";
constexpr char kInterpolatorProp[] = "interpolator";
}  // namespace Scales
}  // namespace JSONSchema_v1

std::vector<std::string> getFieldsFromDataRef(const JSONLocation& data_loc,
                                              const QueryRendererContextShPtr& ctx,
                                              const QueryDataTableShPtr& tablePtr);

std::string getScaleNameFromJSONObj(const JSONLocation& json_loc);
ScaleType getScaleTypeFromJSONObj(const JSONLocation& json_loc);
QueryDataType getScaleDomainDataTypeFromJSONObj(const JSONLocation& json_loc,
                                                const QueryRendererContextShPtr& ctx,
                                                const ScaleType scaleType);
QueryDataType getScaleRangeDataTypeFromJSONObj(const JSONLocation& json_loc,
                                               const QueryRendererContextShPtr& ctx,
                                               const ScaleType scaleType);
std::pair<::GfxDriver::Colors::ColorType, ScaleInterpType>
getScaleRangeColorTypeFromJSONObj(const QueryRendererContext& ctx,
                                  const JSONLocation& json_loc);

AccumulatorType getScaleAccumulatorTypeFromJSONObj(const JSONLocation& json_loc,
                                                   const QueryRendererContext& ctx);

ScaleShPtr createScale(const JSONLocation& json_loc,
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
GfxDriver::Colors::ColorRGBA convertType(const QueryDataType type,
                                         const boost::any& value,
                                         const bool ignore_null);

template <>
GfxDriver::Colors::ColorHSL convertType(const QueryDataType type,
                                        const boost::any& value,
                                        const bool ignore_null);

template <>
GfxDriver::Colors::ColorLAB convertType(const QueryDataType type,
                                        const boost::any& value,
                                        const bool ignore_null);

template <>
GfxDriver::Colors::ColorHCL convertType(const QueryDataType type,
                                        const boost::any& value,
                                        const bool ignore_null);

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_UTILS_H_
