#ifndef QUERYRENDERER_SCALES_SCALE_FACTORY_H_
#define QUERYRENDERER_SCALES_SCALE_FACTORY_H_

#include "Types.h"

#include <string>

namespace QueryRenderer {

class JSONLocation;
class QueryRendererContext;

ScaleShPtr createScale(const JSONLocation& json_loc,
                       QueryRendererContext& ctx,
                       const std::string& name = "",
                       // TODO(croot): expose default as a constant somewhere
                       ScaleType type = ScaleType::kUndefined);

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_SCALES_SCALE_FACTORY_H_
