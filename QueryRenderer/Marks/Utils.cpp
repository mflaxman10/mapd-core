#include "Utils.h"
#include "../Utils/RapidJSONUtils.h"
#include "LineMark.h"
#include "PointMark.h"
#include "PolyMark.h"
#include "SymbolMark.h"
#include "SymbolMark_Proc.h"

namespace QueryRenderer {

GeomType getMarkTypeFromJSONObj(const JSONLocation& json_loc) {
  const auto type_loc = json_loc.getMember(JSONSchema_v1::Marks::kTypeProp);
  RUNTIME_EX_ASSERT(
      type_loc.isValid() && type_loc.isString(),
      RapidJSONUtils::createJsonParseError(
          (type_loc.isValid() ? type_loc : json_loc),
          "A mark object must have a \"" + std::string(JSONSchema_v1::Marks::kTypeProp) +
              "\" string property."));

  std::string strGeomType(type_loc.getString());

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
    THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
        type_loc, "A mark of type \"" + strGeomType + "\" is unsupported."));
  }
  return GeomType::POINTS;
}

BaseMarkUqPtr createMark(const JSONLocation& json_loc,
                         const QueryRendererContextShPtr& ctx) {
  RUNTIME_EX_ASSERT(
      json_loc.isObject(),
      RapidJSONUtils::createJsonParseError(json_loc, "Marks must be objects."));

  switch (getMarkTypeFromJSONObj(json_loc)) {
    case GeomType::POINTS:
      return std::make_unique<PointMark>(json_loc, ctx);
    case GeomType::POLYS:
      return std::make_unique<PolyMark>(json_loc, ctx);
    case GeomType::SYMBOLS:
      return std::make_unique<SymbolMark_Proc>(json_loc, ctx);
    case GeomType::LINES:
      return std::make_unique<LineMark>(json_loc, ctx);
    case GeomType::LEGACY_SYMBOLS:
      return std::make_unique<SymbolMark>(json_loc, ctx);
  }

  return BaseMarkUqPtr();
}

}  // namespace QueryRenderer
