#include "QueryRenderer/Marks/Enums.h"

#include <unordered_map>

#include "GfxDriver/RenderError.h"
#include "QueryRenderer/Utils/StringUtils.h"

namespace QueryRenderer {

std::string to_string(const LineJoinType value) {
  switch (value) {
    case LineJoinType::kBevel:
      return "BEVEL";
    case LineJoinType::kRound:
      return "ROUND";
    case LineJoinType::kMiter:
      return "MITER";
    default:
      return std::to_string(static_cast<int>(value));
  }

  return "";
}

int convertStringToLineJoinEnum(const std::string& val) {
  std::string upper_case = makeUpperCase(val);

  if (upper_case == to_string(LineJoinType::kBevel)) {
    return static_cast<int>(LineJoinType::kBevel);
  } else if (upper_case == to_string(LineJoinType::kRound)) {
    return static_cast<int>(LineJoinType::kRound);
  } else if (upper_case == to_string(LineJoinType::kMiter)) {
    return static_cast<int>(LineJoinType::kMiter);
  }

  return -1;
}

std::string to_string(const SymbolShapeType value) {
  switch (value) {
    case SymbolShapeType::kCircle:
      return "CIRCLE";
    case SymbolShapeType::kSquare:
      return "SQUARE";
    case SymbolShapeType::kCross:
      return "CROSS";
    case SymbolShapeType::kDiamond:
      return "DIAMOND";
    case SymbolShapeType::kTriangleUp:
      return "TRIANGLE-UP";
    case SymbolShapeType::kTriangleDown:
      return "TRIANGLE-DOWN";
    case SymbolShapeType::kTriangleRight:
      return "TRIANGLE-RIGHT";
    case SymbolShapeType::kTriangleLeft:
      return "TRIANGLE-LEFT";
    case SymbolShapeType::kHexagonHoriz:
      return "HEXAGON-HORIZ";
    case SymbolShapeType::kHexagonVert:
      return "HEXAGON-VERT";
    case SymbolShapeType::kWedge:
      return "WEDGE";
    case SymbolShapeType::kArrow:
      return "ARROW";
    case SymbolShapeType::kAirplane:
      return "AIRPLANE";
    case SymbolShapeType::kCOUNT:
      CHECK(false);
  }

  return "";
}

int convertStringToSymbolShapeEnum(const std::string& val) {
  std::string upper_case = makeUpperCase(val);

  if (upper_case == to_string(SymbolShapeType::kCircle)) {
    return static_cast<int>(SymbolShapeType::kCircle);
  } else if (upper_case == to_string(SymbolShapeType::kSquare)) {
    return static_cast<int>(SymbolShapeType::kSquare);
  } else if (upper_case == to_string(SymbolShapeType::kCross)) {
    return static_cast<int>(SymbolShapeType::kCross);
  } else if (upper_case == to_string(SymbolShapeType::kDiamond)) {
    return static_cast<int>(SymbolShapeType::kDiamond);
  } else if (upper_case == to_string(SymbolShapeType::kTriangleUp)) {
    return static_cast<int>(SymbolShapeType::kTriangleUp);
  } else if (upper_case == to_string(SymbolShapeType::kTriangleDown)) {
    return static_cast<int>(SymbolShapeType::kTriangleDown);
  } else if (upper_case == to_string(SymbolShapeType::kTriangleRight)) {
    return static_cast<int>(SymbolShapeType::kTriangleRight);
  } else if (upper_case == to_string(SymbolShapeType::kTriangleLeft)) {
    return static_cast<int>(SymbolShapeType::kTriangleLeft);
  } else if (upper_case == to_string(SymbolShapeType::kHexagonHoriz)) {
    return static_cast<int>(SymbolShapeType::kHexagonHoriz);
  } else if (upper_case == to_string(SymbolShapeType::kHexagonVert)) {
    return static_cast<int>(SymbolShapeType::kHexagonVert);
  } else if (upper_case == to_string(SymbolShapeType::kWedge)) {
    return static_cast<int>(SymbolShapeType::kWedge);
  } else if (upper_case == to_string(SymbolShapeType::kArrow)) {
    return static_cast<int>(SymbolShapeType::kArrow);
  } else if (upper_case == to_string(SymbolShapeType::kAirplane)) {
    return static_cast<int>(SymbolShapeType::kAirplane);
  }

  return -1;
}

static std::unordered_map<std::string, QueryRenderer::AngleUnit>
    string_to_symbol_angle_enum = {{"RADIANS", QueryRenderer::AngleUnit::kRadians},
                                   {"DEGREES", QueryRenderer::AngleUnit::kDegrees}};

int convertStringToAngleUnitEnum(const std::string& val) {
  std::string upper_case = makeUpperCase(val);
  auto rtn = string_to_symbol_angle_enum.find(upper_case);
  if (rtn == string_to_symbol_angle_enum.end()) {
    return -1;
  } else {
    return static_cast<int>(rtn->second);
  }
}

std::string to_string(const AngleUnit value) {
  switch (value) {
    case AngleUnit::kRadians:
      return "RADIANS";
    case AngleUnit::kDegrees:
      return "DEGREES";
  }

  return "";
}

std::string to_string(const GeomType value) {
  switch (value) {
    case GeomType::kPoints:
      return "POINTS";
    case GeomType::kPolys:
      return "POLYS";
    case GeomType::kSymbols:
      return "SYMBOLS";
    case GeomType::kLines:
      return "LINES";
    case GeomType::kLegacySymbols:
      return "LEGACY_SYMBOLS";
  }

  return "";
}

}  // namespace QueryRenderer

std::ostream& operator<<(std::ostream& os, const QueryRenderer::LineJoinType value) {
  os << QueryRenderer::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const QueryRenderer::GeomType value) {
  os << QueryRenderer::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const QueryRenderer::SymbolShapeType value) {
  os << QueryRenderer::to_string(value);
  return os;
}

std::ostream& operator<<(std::ostream& os, const QueryRenderer::AngleUnit value) {
  os << QueryRenderer::to_string(value);
  return os;
}
