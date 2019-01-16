#include "Utils.h"
#include "../../QueryRendererContext.h"
#include "AggXform.h"
#include "Enums.h"
#include "FormulaXform.h"

namespace QueryRenderer {

XformShPtr createTransform(const QueryRendererContextShPtr& ctx,
                           const QueryDataTableShPtr& sourceDataPtr,
                           const JSONLocation& obj_loc) {
  CHECK(ctx && sourceDataPtr);
  RUNTIME_EX_ASSERT(
      obj_loc.isArray(),
      RapidJSONUtils::getJsonParseErrorStr(ctx->getRenderSession(),
                                           obj_loc.getValueRef(),
                                           "Transforms must be defined by an array"));

  auto currSrcData = sourceDataPtr;
  XformShPtr currXform;
  for (size_t i = 0; i < obj_loc.size(); ++i) {
    const auto objitem_loc = obj_loc[i];
    RUNTIME_EX_ASSERT(
        objitem_loc.isObject(),
        RapidJSONUtils::getJsonParseErrorStr(
            ctx->getRenderSession(),
            objitem_loc.getValueRef(),
            "All elements in a transform array must be objects. The element at index " +
                std::to_string(i) + " is not an object."));

    const auto type_loc = objitem_loc.getMember(JSONSchema_v1::Xform::kTypeProp);
    RUNTIME_EX_ASSERT(
        type_loc.isValid() && type_loc.isString(),
        RapidJSONUtils::getJsonParseErrorStr(
            ctx->getRenderSession(),
            type_loc.isValid() ? type_loc.getValueRef() : objitem_loc.getValueRef(),
            "Transform object at index " + std::to_string(i) + " has an invalid \"" +
                std::string(JSONSchema_v1::Xform::kTypeProp) + "\" property. \"" +
                std::string(JSONSchema_v1::Xform::kTypeProp) +
                "\" is required and must be one of the strings " + getXformTypesAsStr() +
                "."));

    auto xformType = convertStringToXformTypeEnum(type_loc.getString());
    RUNTIME_EX_ASSERT(
        xformType >= 0,
        RapidJSONUtils::getJsonParseErrorStr(
            ctx->getRenderSession(),
            type_loc.getValueRef(),
            "Transform object at index " + std::to_string(i) + " has an invalid \"" +
                std::string(JSONSchema_v1::Xform::kTypeProp) + "\" property \"" +
                std::string(type_loc.getString()) + "\". It must be one of the strings " +
                getXformTypesAsStr()));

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

    currXform->initialize(currXform, objitem_loc);
    currSrcData = std::dynamic_pointer_cast<BaseQueryDataTable>(currXform);
  }

  return currXform;
}

}  // namespace QueryRenderer
