#ifndef POINTTEMPLATE_FRAG_H_
#define POINTTEMPLATE_FRAG_H_

#include <string>

namespace QueryRenderer {
struct PointTemplate_Frag {
  static const std::string source;
};

const std::string PointTemplate_Frag::source = R"glsl(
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
// Note that Intel's GLSL compiler seems to prefer not having the flat qualifier on non-vector types
in float fPointSize;
const vec2 halfvec = vec2(0.5);

vec4 getFragColor(in vec4 originalColor) {
  return originalColor;
}

void main() {
  float alpha = 1.0;
  float pixsize = 1.0 / fPointSize;
  vec2 coord = gl_PointCoord + ((gl_SamplePosition - halfvec) * pixsize);
  if (distance(coord, halfvec) > 0.5) {
    discard;
  }
  vec4 fragColor = getFragColor(fColor);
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

#endif  // POINTTEMPLATE_FRAG_H_
