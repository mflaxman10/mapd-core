#ifndef QUERYRENDERER_DATA_TRANSFORMS_UTILS_H_
#define QUERYRENDERER_DATA_TRANSFORMS_UTILS_H_

#include <rapidjson/document.h>
#include <rapidjson/pointer.h>
#include "../../Types.h"
#include "../Types.h"
#include "Types.h"

namespace QueryRenderer {

XformShPtr createTransform(const QueryRendererContextShPtr& ctx,
                           const QueryDataTableShPtr& sourceDataPtr,
                           const rapidjson::Value& obj,
                           const rapidjson::Pointer& objPath);

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_DATA_TRANSFORMS_UTILS_H_
