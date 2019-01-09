#include "Utils.h"
#include "Projection.h"

namespace QueryRenderer {

std::string getProjectionNameFromJSONObj(const JSONLocation& json_loc) {
  RUNTIME_EX_ASSERT(
      json_loc.isObject(),
      RapidJSONUtils::getJsonParseErrorStr(json_loc.getValueRef(),
                                           "projection items must be JSON objects."));

  const auto name_loc = json_loc.getMember(JSONSchema_v1::Projections::kNameProp);
  RUNTIME_EX_ASSERT(
      name_loc.isValid() && name_loc.isString(),
      RapidJSONUtils::getJsonParseErrorStr(
          name_loc.isValid() ? name_loc.getValueRef() : json_loc.getValueRef(),
          "projection objects must contain a \"" +
              std::string(JSONSchema_v1::Projections::kNameProp) +
              "\" string property."));

  return name_loc.getString();
}

ProjectionType getProjectionTypeFromJSONObj(const JSONLocation& json_loc) {
  ProjectionType rtn = ProjectionType::MERCATOR;

  RUNTIME_EX_ASSERT(
      json_loc.isObject(),
      RapidJSONUtils::getJsonParseErrorStr(json_loc.getValueRef(),
                                           "projection items must be JSON objects."));

  const auto type_loc = json_loc.getMember(JSONSchema_v1::Projections::kTypeProp);
  if (type_loc.isValid()) {
    RUNTIME_EX_ASSERT(type_loc.isString(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          type_loc.getValueRef(),
                          "\"" + std::string(JSONSchema_v1::Projections::kTypeProp) +
                              "\" property in projection objects must be a string."));

    std::string strProjType(type_loc.getString());

    if (strProjType == "mercator") {
      rtn = ProjectionType::MERCATOR;
    } else {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          type_loc.getValueRef(),
          "projection type \"" + strProjType + "\" is not a supported type."));
    }
  }

  return rtn;
}

ProjectionShPtr createProjection(const JSONLocation& json_loc,
                                 const QueryRendererContextShPtr& ctx,
                                 const std::string& name,
                                 ProjectionType type) {
  ProjectionShPtr ret(nullptr);
  std::string projectionName(name);
  if (!projectionName.length()) {
    projectionName = getProjectionNameFromJSONObj(json_loc);
  }

  RUNTIME_EX_ASSERT(
      projectionName.length() > 0,
      RapidJSONUtils::getJsonParseErrorStr(
          json_loc.getValueRef(),
          "Projections must have a \"" +
              std::string(JSONSchema_v1::Projections::kNameProp) + "\" property."));

  ProjectionType projectionType(type);
  if (projectionType == ProjectionType::UNDEFINED) {
    projectionType = getProjectionTypeFromJSONObj(json_loc);
  }

  switch (projectionType) {
    case ProjectionType::MERCATOR: {
      ret = ProjectionShPtr(new MercatorProjection(json_loc.getValueRef(),
                                                   json_loc.getPathRef(),
                                                   ctx,
                                                   projectionName,
                                                   projectionType));
    } break;
    default: {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          json_loc.getValueRef(),
          "Projection type for \"" + projectionName + "\" is undefined."));
    }
  }

  return ret;
}

}  // namespace QueryRenderer
