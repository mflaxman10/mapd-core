#pragma once

#include <string>

namespace QueryRenderer {

enum class GeomType { POINTS = 0, POLYS, SYMBOLS, LINES, LEGACY_SYMBOLS };
enum class LineJoinType { BEVEL = 0, ROUND, MITER };
enum class SymbolShapeType {
  CIRCLE = 0,
  SQUARE,
  CROSS,
  DIAMOND,
  TRIANGLE_UP,
  TRIANGLE_DOWN,
  TRIANGLE_RIGHT,
  TRIANGLE_LEFT,
  HEXAGON_HORIZ,
  HEXAGON_VERT,
  WEDGE,

  MAX_SHAPE_TYPE  // ALWAYS LEAVE THIS LAST, AND DO NOT USE
};

enum class AngleUnit { kRadians, kDegrees };

enum class MarkGpuResourceSlot { kFill, kStroke };

std::string to_string(const LineJoinType value);
int convertStringToLineJoinEnum(const std::string& val);

std::string to_string(const SymbolShapeType value);
int convertStringToSymbolShapeEnum(const std::string& val);

std::string to_string(const AngleUnit value);
int convertStringToAngleUnitEnum(const std::string& val);

std::string to_string(const GeomType value);

}  // namespace QueryRenderer

std::ostream& operator<<(std::ostream& os, const ::QueryRenderer::LineJoinType value);
std::ostream& operator<<(std::ostream& os, const ::QueryRenderer::GeomType value);
std::ostream& operator<<(std::ostream& os, const ::QueryRenderer::SymbolShapeType value);
std::ostream& operator<<(std::ostream& os, const ::QueryRenderer::AngleUnit value);
