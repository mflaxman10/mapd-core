// FRAGMENT SHADER

#define IS_MULTISAMPLING <isMultiSampling>
#define DO_DEVICE_LOST_TEST_LOOP <doDeviceLostTestLoop>

layout(location = 0) out vec4 color;
layout(location = 1) out uint idA;
layout(location = 2) out uint idB;
layout(location = 3) out int tableId;

#define numid <numid>

layout(<uniformBufferMemoryLayout>) uniform POINT_FRAG_UBO_TYPE {
  int uTableId;
  int uDataId;
  int uNodeIdx;
#if DO_DEVICE_LOST_TEST_LOOP
  int uTestLoopEnd;
#endif
};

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

  // TODO(scb): unpackUint2x32 does not seem to work with the Spir-v toolchain, though it is supported
  // and the generated Spir-V looks reasonable. Bug? See [BE-3514].
  // uvec2 vals = unpackUint2x32(fPrimitiveId);
  // idA = vals[0];
  // idB = vals[1];
  idA = uint32_t(fPrimitiveId);
  idB = uint32_t(uint64_t(fPrimitiveId) >> uint64_t(32));

  tableId = sign(uTableId) * ((abs(uTableId + 1) << 17) | ((uDataId + 1) << 12) | (uNodeIdx + 1));
}
