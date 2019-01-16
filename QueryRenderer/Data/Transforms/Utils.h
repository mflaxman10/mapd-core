#ifndef QUERYRENDERER_DATA_TRANSFORMS_UTILS_H_
#define QUERYRENDERER_DATA_TRANSFORMS_UTILS_H_

#include <rapidjson/document.h>
#include <rapidjson/pointer.h>
#include "../../Types.h"
#include "../../Utils/RapidJSONUtils.h"
#include "../Types.h"
#include "Types.h"

namespace QueryRenderer {

namespace JSONSchema_v1 {
namespace Xform {
constexpr char kFieldProp[] = "fields";
constexpr char kOpsProp[] = "ops";
constexpr char kAsProp[] = "as";
constexpr char kTypeProp[] = "type";
constexpr char kApproximateProp[] = "approximate";
constexpr char kNumBinsProp[] = "numBins";
constexpr char kNumQuantilesProp[] = "numQuantiles";
constexpr char kIncludeExtremaProp[] = "includeExtrema";
constexpr char kExprProp[] = "expr";
}  // namespace Xform
}  // namespace JSONSchema_v1

XformShPtr createTransform(const QueryRendererContextShPtr& ctx,
                           const QueryDataTableShPtr& sourceDataPtr,
                           const JSONLocation& obj_loc);

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_TRANSFORMS_UTILS_H_
