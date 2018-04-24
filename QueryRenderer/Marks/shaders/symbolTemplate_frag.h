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

#define isFillPass <isFillPass>
#define isCircle <isCircle>

layout(location = 0) out vec4 color;
layout(location = 1) out uint idA;
layout(location = 2) out uint idB;
layout(location = 3) out int tableId;

#define inTid <inTidType>
#define inTidEnum <inTidEnum>

// start input data
uniform int uTableId;
uniform int uDataId;
uniform int uNodeIdx;
flat in inTid fId;
flat in vec4 fColor;
#if isCircle == 1
flat in float fWidth;
flat in float fHeight;
in vec2 fouterUVCoord;
#if isFillPass == 0
in vec2 finnerUVCoord;
flat in float fStrokeWidth;
#endif
const vec2 halfvec = vec2(0.5);
#endif
// end input data

vec4 getFragColor(in vec4 origColor) {
  return origColor;
}

void main() {
  float alpha = 1.0;
#if isCircle == 1
#if isFillPass == 1
  float minDim = min(fWidth, fHeight);
  if (minDim <= 1.0) {
    alpha = 0.5 * minDim;
  } else if (minDim <= 2.0) {
    alpha = 0.75 - (minDim - 1.0) * 0.25;
  } else {
    vec2 pixsize = vec2(1.0 / fWidth, 1.0 / fHeight);
    vec2 coord = fouterUVCoord + ((gl_SamplePosition - halfvec) * pixsize);
    float dist = distance(coord, halfvec);
    if (dist > 0.5) {
      discard;
    }
  }
#else
  vec2 pixsize = vec2(1.0 / fWidth, 1.0 / fHeight);
  vec2 offset = (gl_SamplePosition - halfvec) * pixsize;
  float dist = distance(fouterUVCoord + offset, halfvec);
  if (dist > 0.5) {
    discard;
  }
  dist = distance(finnerUVCoord + offset, halfvec);
  if (dist < 0.5) {
    discard;
  }
#endif
#endif
  vec4 fragColor = getFragColor(fColor);
  fragColor.a *= alpha;
  color = vec4(fragColor.rgb * fragColor.a, fragColor.a);
#if inTidEnum == UNSIGNED_INT64_NV
  uvec2 vals = unpackUint2x32(fId);
  idA = vals[0];
  idB = vals[1];
#elif inTidEnum == INT64_NV
  ivec2 vals = unpackInt2x32(fId);
  idA = uint(vals[0]);
  idB = uint(vals[1]);
#else
  idA = fId;
  idB = 0;
#endif
  tableId = sign(uTableId) * ((abs(uTableId + 1) << 17) | ((uDataId + 1) << 12) | (uNodeIdx + 1));
}
)glsl";

}  // namespace QueryRenderer

#endif  // SYMBOLTEMPLATE_FRAG_H_
