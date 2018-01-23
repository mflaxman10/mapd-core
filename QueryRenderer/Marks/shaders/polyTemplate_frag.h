#ifndef POLYTEMPLATE_FRAG_H_
#define POLYTEMPLATE_FRAG_H_

#include <string>

namespace QueryRenderer {
struct PolyTemplate_Frag {
  static const std::string source;
};

const std::string PolyTemplate_Frag::source =
    R"glsl(
#version 450 core

layout(location = 0) out vec4 color;
layout(location = 1) out uint idA;
layout(location = 2) out uint idB;
layout(location = 3) out int tableId;

#define inTid <inTidType>
#define inTidEnum <inTidEnum>

uniform int uTableId;
uniform int uDataId;
uniform int uNodeIdx;
flat in inTid fPrimitiveId;

#define usePerVertColor <usePerVertColor>
#if usePerVertColor == 1
in vec4 fColor;
#else
flat in vec4 fColor;
#endif
    
#define usePerVertOpacity <usePerVertOpacity>
#if usePerVertOpacity == 1
in float fOpacity;
#else
flat in float fOpacity;
#endif

#define usePerVertFillOpacity <usePerVertFillOpacity>
#if usePerVertFillOpacity == 1
in float fFillOpacity;
#else
flat in float fFillOpacity;
#endif

void main() {
    // TODO(croot): do some kind of temporary anti-aliasing?
    color = vec4(fColor.rgb, fColor.a * fOpacity * fFillOpacity);
    // make sure the color is premultipled
    color.rgb *= color.a;
#if inTidEnum == UNSIGNED_INT64_NV
    uvec2 vals = unpackUint2x32(fPrimitiveId);
    idA = vals[0];
    idB = vals[1];
#elif inTidEnum == INT64_NV
    ivec2 vals = unpackInt2x32(fPrimitiveId);
    idA = uint(vals[0]);
    idB = uint(vals[1]);
#else
    idA = fPrimitiveId;
    idB = 0;
#endif
    tableId = sign(uTableId) * ((abs(uTableId + 1) << 17) | ((uDataId + 1) << 12) | (uNodeIdx + 1));
}
)glsl";

}  // namespace QueryRenderer

#endif  // POLYTEMPLATE_FRAG_H_
