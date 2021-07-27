// FRAGMENT SHADER
#include <Outputs/output_ID.glsl>

#define IS_MULTISAMPLING <isMultiSampling>
#define DO_DEVICE_LOST_TEST_LOOP <doDeviceLostTestLoop>

// outputs
layout(location = 0) out vec4 color;

#if DO_DEVICE_LOST_TEST_LOOP
layout(<uniformBufferMemoryLayout>) uniform POINT_FRAG_UBO_TYPE {
  int uTestLoopEnd;
};
#endif

layout(location = 0) flat in uint64_t fPrimitiveId;
// location 1 reserved for accumIdx injection
layout(location = 2) flat in vec4 fColor;
layout(location = 3) flat in float fPointSize;

const vec2 halfvec = vec2(0.5);

vec4 getFragColor(in vec4 originalColor) {
  return originalColor;
}

void main() {
  float alpha = 1.0;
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

  vec4 fragColor = getFragColor(fColor);
  fragColor.a *= alpha;

#if DO_DEVICE_LOST_TEST_LOOP
  int x = 1;
  float y = 0.0;
  // This loop should trigger device lost
  while (x > uTestLoopEnd) {
    y = float(x) * sqrt(y) + 4.0;
    x++;
  }
  // Use the result to prevent dead code removal
  if (uTestLoopEnd == 0) {
    fragColor = fragColor * y;
  }
#endif

  color = vec4(fragColor.rgb * fragColor.a, fragColor.a);
  writeOutput_ID(fPrimitiveId);
}
