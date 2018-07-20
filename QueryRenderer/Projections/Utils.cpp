#include "Utils.h"
#include "Projection.h"

namespace QueryRenderer {

std::string getProjectionNameFromJSONObj(const rapidjson::Value& obj) {
  RUNTIME_EX_ASSERT(obj.IsObject(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        obj, "projection items must be JSON objects."));

  rapidjson::Value::ConstMemberIterator itr;
  RUNTIME_EX_ASSERT(
      (itr = obj.FindMember("name")) != obj.MemberEnd() && itr->value.IsString(),
      RapidJSONUtils::getJsonParseErrorStr(
          obj, "projection objects must contain a \"name\" string property."));

  return itr->value.GetString();
}

ProjectionType getProjectionTypeFromJSONObj(const rapidjson::Value& obj) {
  ProjectionType rtn = ProjectionType::MERCATOR;

  RUNTIME_EX_ASSERT(obj.IsObject(),
                    RapidJSONUtils::getJsonParseErrorStr(
                        obj, "projection items must be JSON objects."));

  rapidjson::Value::ConstMemberIterator itr;
  if ((itr = obj.FindMember("type")) != obj.MemberEnd()) {
    RUNTIME_EX_ASSERT(
        itr->value.IsString(),
        RapidJSONUtils::getJsonParseErrorStr(
            itr->value, "\"type\" property in projection objects must be a string."));

    std::string strProjType(itr->value.GetString());

    if (strProjType == "mercator") {
      rtn = ProjectionType::MERCATOR;
    } else {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          obj, "projection type \"" + strProjType + "\" is not a supported type."));
    }
  }

  return rtn;
}

ProjectionShPtr createProjection(const rapidjson::Value& obj,
                                 const rapidjson::Pointer& objPath,
                                 const QueryRendererContextShPtr& ctx,
                                 const std::string& name,
                                 ProjectionType type) {
  ProjectionShPtr ret(nullptr);
  std::string projectionName(name);
  if (!projectionName.length()) {
    projectionName = getProjectionNameFromJSONObj(obj);
  }

  RUNTIME_EX_ASSERT(projectionName.length() > 0,
                    RapidJSONUtils::getJsonParseErrorStr(
                        obj, "Projections must have a \"name\" property."));

  ProjectionType projectionType(type);
  if (projectionType == ProjectionType::UNDEFINED) {
    projectionType = getProjectionTypeFromJSONObj(obj);
  }

  switch (projectionType) {
    case ProjectionType::MERCATOR: {
      ret = ProjectionShPtr(
          new MercatorProjection(obj, objPath, ctx, projectionName, projectionType));
    } break;
    default: {
      THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
          obj, "Projection type for \"" + projectionName + "\" is undefined."));
    }
  }

  return ret;
}

}  // namespace QueryRenderer
