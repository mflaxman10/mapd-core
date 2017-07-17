#ifndef SYMBOLTEMPLATE_FRAG_H_
#define SYMBOLTEMPLATE_FRAG_H_

#include <string>

namespace QueryRenderer {
struct SymbolTemplate_Frag {
  static const std::string source;
};

const std::string SymbolTemplate_Frag::source =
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
flat in vec4 fColor;
flat in uint fShapeType;
flat in float fPointSize;
in vec2 fouterUVCoord;

vec4 getFragColor() {
  return fColor;
}

void main() {
  float alpha = 1.0;
  if (fShapeType == 0) {
    float dist = distance(fouterUVCoord, vec2(0.5));
    if (fPointSize < 3.0) {
      if (dist > 0.5) {
        discard;
      }
    } else {
      float delta = fwidth(dist);
      alpha = 1.0 - smoothstep(0.5-delta, 0.5, dist);
      if (alpha == 0.0) {
        discard;
      }
    }
  }

  vec4 fragColor = getFragColor();
  fragColor.a *= alpha;
  color = vec4(fragColor.rgb * fragColor.a, fragColor.a);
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

#endif  // SYMBOLTEMPLATE_FRAG_H_
