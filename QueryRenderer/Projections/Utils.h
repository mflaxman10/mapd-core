#ifndef QUERYRENDERER_PROJECTIONS_UTILS_H_
#define QUERYRENDERER_PROJECTIONS_UTILS_H_

#include "../Types.h"
#include "Types.h"
#include "rapidjson/document.h"
#include "rapidjson/pointer.h"

#include "../Utils/RapidJSONUtils.h"

namespace QueryRenderer {

namespace JSONSchema_v1 {
namespace Projections {
// mercator proj props
constexpr char kBoundsProp[] = "bounds";
constexpr char kXProp[] = "x";
constexpr char kYProp[] = "y";
constexpr char kNameProp[] = "name";
constexpr char kTypeProp[] = "type";
}  // namespace Projections
}  // namespace JSONSchema_v1

std::string getProjectionNameFromJSONObj(const JSONLocation& json_loc);

ProjectionType getProjectionTypeFromJSONObj(const JSONLocation& json_loc);

ProjectionShPtr createProjection(const JSONLocation& json_loc,
                                 const QueryRendererContextShPtr& ctx,
                                 const std::string& name = "",
                                 ProjectionType type = ProjectionType::UNDEFINED);
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_PROJECTIONS_UTILS_H_
