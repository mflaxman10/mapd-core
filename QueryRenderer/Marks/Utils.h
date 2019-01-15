#ifndef QUERYRENDERER_MARKS_UTILS_H_
#define QUERYRENDERER_MARKS_UTILS_H_

#include "../Types.h"
#include "../Utils/RapidJSONUtils.h"
#include "Enums.h"
#include "Types.h"

namespace QueryRenderer {

namespace JSONSchema_v1 {
namespace Marks {
constexpr char kTypeProp[] = "type";
constexpr char kFromProp[] = "from";
constexpr char kDataProp[] = "data";
constexpr char kTransformProp[] = "transform";
constexpr char kProjectionProp[] = "projection";
constexpr char kPropertiesProp[] = "properties";
constexpr char kFieldProp[] = "field";
constexpr char kValueProp[] = "value";
constexpr char kScaleProp[] = "scale";
constexpr char kColorSpaceProp[] = "colorSpace";
}  // namespace Marks
}  // namespace JSONSchema_v1

GeomType getMarkTypeFromJSONObj(const JSONLocation& json_loc);
BaseMarkUqPtr createMark(const JSONLocation& json_loc,
                         const QueryRendererContextShPtr& ctx);

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_MARKS_UTILS_H_
