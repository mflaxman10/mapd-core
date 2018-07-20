#ifndef QUERYRENDERER_PROJECTIONS_UTILS_H_
#define QUERYRENDERER_PROJECTIONS_UTILS_H_

#include "../Types.h"
#include "Types.h"
#include "rapidjson/document.h"
#include "rapidjson/pointer.h"

#include "../Utils/RapidJSONUtils.h"

namespace QueryRenderer {

std::string getProjectionNameFromJSONObj(const rapidjson::Value& obj);

ProjectionType getProjectionTypeFromJSONObj(const rapidjson::Value& obj);

ProjectionShPtr createProjection(const rapidjson::Value& obj,
                                 const rapidjson::Pointer& objPath,
                                 const QueryRendererContextShPtr& ctx,
                                 const std::string& name = "",
                                 ProjectionType type = ProjectionType::UNDEFINED);
}  // namespace QueryRenderer

#endif  // QUERYRENDERER_PROJECTIONS_UTILS_H_
