#include "Utils.h"
#include "../Utils/RapidJSONUtils.h"
#include "LineMark.h"
#include "PointMark.h"
#include "PolyMark.h"
#include "SymbolMark.h"
#include "SymbolMark_Proc.h"

namespace QueryRenderer {

GeomType getMarkTypeFromJSONObj(const rapidjson::Value& obj) {
  rapidjson::Value::ConstMemberIterator itr;
  RUNTIME_EX_ASSERT(
      (itr = obj.FindMember("type")) != obj.MemberEnd() && itr->value.IsString(),
      RapidJSONUtils::getJsonParseErrorStr(
          obj, "a mark object must have a \"type\" string property."));

  std::string strGeomType(itr->value.GetString());

  if (strGeomType == "points") {
    return GeomType::POINTS;
  } else if (strGeomType == "polys") {
    return GeomType::POLYS;
  } else if (strGeomType == "lines") {
    return GeomType::LINES;
  } else if (strGeomType == "symbol") {
    return GeomType::SYMBOLS;
  } else if (strGeomType == "legacysymbol") {
    return GeomType::LEGACY_SYMBOLS;
  } else {
    THROW_RUNTIME_EX(RapidJSONUtils::getJsonParseErrorStr(
        obj, "a mark of type \"" + strGeomType + "\" is unsupported."));
  }
  return GeomType::POINTS;
}

GeomConfigShPtr createMark(const rapidjson::Value& obj,
                           const rapidjson::Pointer& objPath,
                           const QueryRendererContextShPtr& ctx) {
  RUNTIME_EX_ASSERT(obj.IsObject(),
                    RapidJSONUtils::getJsonParseErrorStr(obj, "marks must be objects."));

  switch (getMarkTypeFromJSONObj(obj)) {
    case GeomType::POINTS:
      return GeomConfigShPtr(new PointMark(obj, objPath, ctx));
    case GeomType::POLYS:
      return GeomConfigShPtr(new PolyMark(obj, objPath, ctx));
    case GeomType::SYMBOLS:
      return GeomConfigShPtr(new SymbolMark_Proc(obj, objPath, ctx));
    case GeomType::LINES:
      return GeomConfigShPtr(new LineMark(obj, objPath, ctx));
    case GeomType::LEGACY_SYMBOLS:
      return GeomConfigShPtr(new SymbolMark(obj, objPath, ctx));
  }

  return GeomConfigShPtr(nullptr);
}

}  // namespace QueryRenderer
