// FRAGMENT SHADER

#define IS_MULTISAMPLING <isMultiSampling>
#define DO_DEVICE_LOST_TEST_LOOP <doDeviceLostTestLoop>

#if DO_DEVICE_LOST_TEST_LOOP
layout(<uniformBufferMemoryLayout>) uniform POINT_FRAG_UBO_TYPE {
  int uTestLoopEnd;
};
#endif

layout(location = 0) flat in uint64_t fRowId;
// location 1 reserved for accumIdx injection
layout(location = 2) flat in vec4 fColor;
layout(location = 3) flat in float fPointSize;

const vec2 halfvec = vec2(0.5);

void maybeDiscard() {
#if IS_MULTISAMPLING
  float pixsize = 1.0 / fPointSize;
  vec2 coord = gl_PointCoord + ((gl_SamplePosition - halfvec) * pixsize);
  // using (0.5 - pixsize) shrinks the circle diameter by 2 pixels to compensate for
  // the extra 2 pixel diameter pad to avoid multi-sampling issues
  if (distance(coord, halfvec) > (0.5 - pixsize)) {
    discard;
  }
#else
  if (distance(gl_PointCoord, halfvec) > 0.5) {
    discard;
  }
#endif
}

#if DO_DEVICE_LOST_TEST_LOOP
vec4 triggerDeviceLost() {
  vec4 rtnColor = fColor;
  int x = 1;
  float y = 1.0;
  // This loop should trigger device lost
  while (x > uTestLoopEnd) {
    y = float(x) * sqrt(y) + 4.0;
    x++;
    if (x++ > 65535) {
      x = 1;
    }
  }
  // Use the result to prevent dead code removal
  return rtnColor * y;
}
#endif

vec4 getFragmentColorOrDiscard() {
  maybeDiscard();

#if DO_DEVICE_LOST_TEST_LOOP
  return triggerDeviceLost();
#else
  return fColor;
#endif
}
