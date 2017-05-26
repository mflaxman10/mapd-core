#ifndef QUERYRENDERER_MARKS_ENUMS_H_
#define QUERYRENDERER_MARKS_ENUMS_H_

#include <string>

namespace QueryRenderer {

enum class GeomType { POINTS = 0, POLYS };  // LINES
enum class LineJoinType { BEVEL = 0, ROUND, MITER };

std::string to_string(const LineJoinType value);
int convertStringToLineJoinEnum(const std::string& val);

std::string to_string(const GeomType value);

}  // namespace QueryRenderer

std::ostream& operator<<(std::ostream& os, const QueryRenderer::LineJoinType value);
std::ostream& operator<<(std::ostream& os, const QueryRenderer::GeomType value);

#endif  // QUERYRENDERER_MARKS_ENUMS_H_
