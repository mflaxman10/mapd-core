#include "QueryRenderer/Marks/Enums.h"

#include <unordered_map>

#include "GfxDriver/RenderError.h"
#include "QueryRenderer/Utils/StringUtils.h"

namespace QueryRenderer {

std::string to_string(const LineJoinType value) {
  switch (value) {
    case LineJoinType::BEVEL:
      return "BEVEL";
    case LineJoinType::ROUND:
      return "ROUND";
    case LineJoinType::MITER:
      return "MITER";
    default:
      return std::to_string(static_cast<int>(value));
  }

  return "";
}

int convertStringToLineJoinEnum(const std::string& val) {
  std::string uppercase = makeUpperCase(val);

  if (uppercase == to_string(LineJoinType::BEVEL)) {
    return static_cast<int>(LineJoinType::BEVEL);
  } else if (uppercase == to_string(LineJoinType::ROUND)) {
    return static_cast<int>(LineJoinType::ROUND);
  } else if (uppercase == to_string(LineJoinType::MITER)) {
    return static_cast<int>(LineJoinType::MITER);
  }

  return -1;
}

std::string to_string(const SymbolShapeType value) {
  switch (value) {
    case SymbolShapeType::CIRCLE:
      return "CIRCLE";
    case SymbolShapeType::SQUARE:
      return "SQUARE";
    case SymbolShapeType::CROSS:
      return "CROSS";
    case SymbolShapeType::DIAMOND:
      return "DIAMOND";
    case SymbolShapeType::TRIANGLE_UP:
      return "TRIANGLE-UP";
    case SymbolShapeType::TRIANGLE_DOWN:
      return "TRIANGLE-DOWN";
    case SymbolShapeType::TRIANGLE_RIGHT:
      return "TRIANGLE-RIGHT";
    case SymbolShapeType::TRIANGLE_LEFT:
      return "TRIANGLE-LEFT";
    case SymbolShapeType::HEXAGON_HORIZ:
      return "HEXAGON-HORIZ";
    case SymbolShapeType::HEXAGON_VERT:
      return "HEXAGON-VERT";
    case SymbolShapeType::WEDGE:
      return "WEDGE";
    case SymbolShapeType::MAX_SHAPE_TYPE:
      CHECK(false);
  }

  return "";
}

int convertStringToSymbolShapeEnum(const std::string& val) {
  std::string uppercase = makeUpperCase(val);

  if (uppercase == to_string(SymbolShapeType::CIRCLE)) {
    return static_cast<int>(SymbolShapeType::CIRCLE);
  } else if (uppercase == to_string(SymbolShapeType::SQUARE)) {
    return static_cast<int>(SymbolShapeType::SQUARE);
  } else if (uppercase == to_string(SymbolShapeType::CROSS)) {
    return static_cast<int>(SymbolShapeType::CROSS);
  } else if (uppercase == to_string(SymbolShapeType::DIAMOND)) {
    return static_cast<int>(SymbolShapeType::DIAMOND);
  } else if (uppercase == to_string(SymbolShapeType::TRIANGLE_UP)) {
    return static_cast<int>(SymbolShapeType::TRIANGLE_UP);
  } else if (uppercase == to_string(SymbolShapeType::TRIANGLE_DOWN)) {
    return static_cast<int>(SymbolShapeType::TRIANGLE_DOWN);
  } else if (uppercase == to_string(SymbolShapeType::TRIANGLE_RIGHT)) {
    return static_cast<int>(SymbolShapeType::TRIANGLE_RIGHT);
  } else if (uppercase == to_string(SymbolShapeType::TRIANGLE_LEFT)) {
    return static_cast<int>(SymbolShapeType::TRIANGLE_LEFT);
  } else if (uppercase == to_string(SymbolShapeType::HEXAGON_HORIZ)) {
    return static_cast<int>(SymbolShapeType::HEXAGON_HORIZ);
  } else if (uppercase == to_string(SymbolShapeType::HEXAGON_VERT)) {
    return static_cast<int>(SymbolShapeType::HEXAGON_VERT);
  } else if (uppercase == to_string(SymbolShapeType::WEDGE)) {
    return static_cast<int>(SymbolShapeType::WEDGE);
  }

  return -1;
}

static std::unordered_map<std::string, QueryRenderer::AngleUnit>
    string_to_symbol_angle_enum = {{"RADIANS", QueryRenderer::AngleUnit::kRadians},
                                   {"DEGREES", QueryRenderer::AngleUnit::kDegrees}};

int convertStringToSymbolAngleUnitEnum(const std::string& val) {
  std::string uppercase = makeUpperCase(val);
  auto rtn = string_to_symbol_angle_enum.find(uppercase);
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
    case GeomType::POINTS:
      return "POINTS";
    case GeomType::POLYS:
      return "POLYS";
    case GeomType::SYMBOLS:
      return "SYMBOLS";
    case GeomType::LINES:
      return "LINES";
    case GeomType::LEGACY_SYMBOLS:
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
