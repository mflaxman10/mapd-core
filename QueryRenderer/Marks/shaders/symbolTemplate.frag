// FRAGMENT SHADER

#define isFillPass <isFillPass>
#define isCircle <isCircle>

// start input data
layout(location = 0) flat in uint64_t fRowId;
// location 1 reserved for accumIdx injection
layout(location = 2) flat in vec4 fColor;
#if isCircle == 1
layout(location = 3) flat in float fWidth;
layout(location = 4) flat in float fHeight;
layout(location = 5) in vec2 fouterUVCoord;
#if isFillPass == 0
layout(location = 6) in vec2 finnerUVCoord;
layout(location = 7) flat in float fStrokeWidth;
#endif
const vec2 halfvec = vec2(0.5);
#endif
// end input data

float getAlphaOrDiscard() {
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
  return alpha;
}

void maybeDiscard() {
  getAlphaOrDiscard();
}

vec4 getFragmentColorOrDiscard() {
  return vec4(fColor.rgb, getAlphaOrDiscard());
}
