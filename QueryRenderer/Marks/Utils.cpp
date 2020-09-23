#include "QueryRenderer/Marks/Utils.h"

#include "QueryRenderer/Marks/LineMark.h"
#include "QueryRenderer/Marks/PointMark.h"
#include "QueryRenderer/Marks/PolyMark.h"
#include "QueryRenderer/Marks/SymbolMark.h"
#include "QueryRenderer/Marks/SymbolMark_Proc.h"
#include "QueryRenderer/Utils/RapidJSONUtils.h"

namespace QueryRenderer {

GeomType getMarkTypeFromJSONObj(const JSONLocation& json_loc) {
  const auto type_loc = json_loc.getMember(JSONSchema_v1::Marks::kTypeProp);
  RUNTIME_EX_ASSERT(
      type_loc.isValid() && type_loc.isString(),
      RapidJSONUtils::createJsonParseError(
          (type_loc.isValid() ? type_loc : json_loc),
          "A mark object must have a \"" + std::string(JSONSchema_v1::Marks::kTypeProp) +
              "\" string property."));

  std::string str_geom_type(type_loc.getString());

  if (str_geom_type == "points") {
    return GeomType::kPoints;
  } else if (str_geom_type == "polys") {
    return GeomType::kPolys;
  } else if (str_geom_type == "lines") {
    return GeomType::kLines;
  } else if (str_geom_type == "symbol") {
    return GeomType::kSymbols;
  } else if (str_geom_type == "legacysymbol") {
    return GeomType::kLegacySymbols;
  } else {
    THROW_RUNTIME_EX(RapidJSONUtils::createJsonParseError(
        type_loc, "A mark of type \"" + str_geom_type + "\" is unsupported."));
  }
  return GeomType::kPoints;
}

BaseMarkUqPtr createMark(const JSONLocation& json_loc, QueryRendererContext& ctx) {
  RUNTIME_EX_ASSERT(
      json_loc.isObject(),
      RapidJSONUtils::createJsonParseError(json_loc, "Marks must be objects."));

  switch (getMarkTypeFromJSONObj(json_loc)) {
    case GeomType::kPoints:
      return std::make_unique<PointMark>(json_loc, ctx);
    case GeomType::kPolys:
      return std::make_unique<PolyMark>(json_loc, ctx);
    case GeomType::kSymbols:
      return std::make_unique<SymbolMark_Proc>(json_loc, ctx);
    case GeomType::kLines:
      return std::make_unique<LineMark>(json_loc, ctx);
    case GeomType::kLegacySymbols:
      return std::make_unique<SymbolMark>(json_loc, ctx);
  }

  return BaseMarkUqPtr();
}

}  // namespace QueryRenderer
