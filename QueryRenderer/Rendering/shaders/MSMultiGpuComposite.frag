layout(location = 0) out vec4 color;
layout(location = 1) out uint idA;
layout(location = 2) out uint idB;
layout(location = 3) out uint tableId;

#define doMultiSample <doMultiSample>
#define numSamples <numSamples>

#if doMultiSample == 1
uniform sampler2DArray[numSamples] rgbaArraySampler;
#else
uniform sampler2DArray rgbaArraySampler;
#endif
uniform usampler2DArray id1AArraySampler;
uniform usampler2DArray id1BArraySampler;
uniform usampler2DArray id2ArraySampler;

layout(<uniformBufferMemoryLayout>) uniform EGL_MULTI_GPU_COMPOSITE_FRAG_UBO_TYPE {
  int usedIndexRangeStart;
  int usedIndexRangeEnd;
  uint usedIndexBitmap;
  int useIds;
  int passIdx;
};

void main() {
  vec4 dstColor = vec4(0, 0, 0, 0);
  vec4 srcColor = vec4(0, 0, 0, 0);
  float dstFactor = 1.0;

  uint primitiveId1A = 0;
  uint primitiveId1B = 0;
  uint primitiveTableId = 0;
  int i = usedIndexRangeEnd;
  int idIdx = -1;

  while (i >= usedIndexRangeStart) {
    // doing our own blend here to avoid mulitple texture lookups.
    // We're doing the same blend according to:
    // glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA)
    // glBlendEquationsSeparate(GL_ADD);
    // This is what is being done in the query rendering, but if that
    // were to ever change, we'd have to change that here as well.
    // These options could be exposed via specialization constants.

    if (((1 << i) & usedIndexBitmap) != 0) {
#if doMultiSample == 1
      srcColor = texelFetch(rgbaArraySampler[gl_SampleID], ivec3(gl_FragCoord.xy, i), 0);
#else
      srcColor = texelFetch(rgbaArraySampler, ivec3(gl_FragCoord.xy, i), 0);
#endif

      if (srcColor.a > 0.0) {
        if (idIdx < 0) {
          idIdx = i;
        }
        dstColor = vec4(dstFactor * srcColor.rgb + dstColor.rgb,
                        dstFactor * srcColor.a + dstColor.a);
        dstFactor *= 1.0 - srcColor.a;

        if (dstFactor <= 0.0) {
          break;
        }
      }
    }
    --i;
  }

  if (passIdx > 0 && idIdx < 0) {
    discard;
  }

  if (useIds == 1) {
    primitiveId1A = texelFetch(id1AArraySampler, ivec3(gl_FragCoord.xy, idIdx), 0).r;
    primitiveId1B = texelFetch(id1BArraySampler, ivec3(gl_FragCoord.xy, idIdx), 0).r;
    primitiveTableId = texelFetch(id2ArraySampler, ivec3(gl_FragCoord.xy, idIdx), 0).r;
    idA = primitiveId1A;
    idB = primitiveId1B;
    tableId = primitiveTableId;
  }

  color = dstColor;
}
