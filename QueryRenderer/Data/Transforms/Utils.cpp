#include "Utils.h"
#include "Enums.h"
#include "AggXform.h"
#include "FormulaXform.h"
#include "../../Utils/RapidJSONUtils.h"
#include "../../QueryRendererContext.h"

namespace QueryRenderer {

XformShPtr createTransform(const QueryRendererContextShPtr& ctx,
                           const QueryDataTableShPtr& sourceDataPtr,
                           const rapidjson::Value& obj,
                           const rapidjson::Pointer& objPath) {
  CHECK(ctx && sourceDataPtr);
  RUNTIME_EX_ASSERT(
      obj.IsArray(),
      RapidJSONUtils::getJsonParseErrorStr(ctx->getUserWidgetIds(), obj, "Transforms must be defined by an array"));

  rapidjson::Value::ConstMemberIterator itr;
  const std::string typeProp = "type";
  auto currSrcData = sourceDataPtr;
  XformShPtr currXform;
  for (int i = 0; i < static_cast<int>(obj.Size()); ++i) {
    RUNTIME_EX_ASSERT(
        obj[i].IsObject(),
        RapidJSONUtils::getJsonParseErrorStr(ctx->getUserWidgetIds(),
                                             obj,
                                             "All elements in a transform array must be objects. The element " +
                                                 RapidJSONUtils::getObjAsString(obj[i]) + " at index " +
                                                 std::to_string(i) + " is not an object."));

    RUNTIME_EX_ASSERT((itr = obj[i].FindMember(typeProp.c_str())) != obj[i].MemberEnd() && itr->value.IsString(),
                      RapidJSONUtils::getJsonParseErrorStr(
                          ctx->getUserWidgetIds(),
                          obj,
                          "Transform object " + RapidJSONUtils::getObjAsString(obj[i]) + " at index " +
                              std::to_string(i) + " has an invalid \"" + typeProp + "\" property. \"" + typeProp +
                              "\" is required and must be one of the strings " + getXformTypesAsStr() + "."));

    auto xformType = convertStringToXformTypeEnum(itr->value.GetString());
    RUNTIME_EX_ASSERT(
        xformType >= 0,
        RapidJSONUtils::getJsonParseErrorStr(ctx->getUserWidgetIds(),
                                             obj,
                                             "Transform object " + RapidJSONUtils::getObjAsString(obj[i]) +
                                                 " at index " + std::to_string(i) + " has an invalid \"" + typeProp +
                                                 "\" property \"" + std::string(itr->value.GetString()) +
                                                 "\". It must be one of the strings " + getXformTypesAsStr()));

    switch (static_cast<XformType>(xformType)) {
      case XformType::AGGREGATE:
        currXform.reset(new AggXform(ctx, currSrcData));
        break;
      case XformType::FORMULA:
        currXform.reset(new FormulaXform(ctx, currSrcData));
        break;
      case XformType::MAX_XFORM_TYPE:
        CHECK(false);
        break;
    }

    currXform->initialize(currXform, obj[i], objPath.Append(i));
    currSrcData = std::dynamic_pointer_cast<BaseQueryDataTable>(currXform);
  }

  return currXform;
}

}  // namespace QueryRenderer
