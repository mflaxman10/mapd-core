#ifndef QUERYRENDERER_EGLMULTIGPUCOMPOSITEFRAG_H_
#define QUERYRENDERER_EGLMULTIGPUCOMPOSITEFRAG_H_

#include <string>

namespace QueryRenderer {

struct EGLMultiGpuComposite_frag {
  static const std::string source;
};

const std::string EGLMultiGpuComposite_frag::source = R"glsl(
#version 450 core

layout(location = 0) out vec4 color;
layout(location = 1) out uint idA;
layout(location = 2) out uint idB;
layout(location = 3) out int tableId;

subroutine void compositeFunc();
subroutine uniform compositeFunc Compositor;

#define doMultiSample <doMultiSample>
#define numSamples <numSamples>

#if doMultiSample==1
uniform sampler2DArray[numSamples] rgbaArraySampler;
uniform usampler2DArray id1AArraySampler;
uniform usampler2DArray id1BArraySampler;
uniform isampler2DArray id2ArraySampler;
#else
uniform sampler2DArray rgbaArraySampler;
uniform usampler2DArray id1AArraySampler;
uniform usampler2DArray id1BArraySampler;
uniform isampler2DArray id2ArraySampler;
#endif

uniform int rgbaArraySize;
uniform int idArraySize;
uniform int idBArraySize;
uniform int passIdx;
subroutine(compositeFunc) void compositeColor() {
  vec4 dstColor = vec4(0,0,0,0);
  vec4 srcColor = vec4(0,0,0,0);
  float dstFactor = 1.0;

  uint primitiveId1A = 0;
  uint primitiveId1B = 0;
  int primitiveTableId = 0;
  int i = rgbaArraySize - 1;
  int idIdx = -1;

  while (i >= 0) {

    // doing our own blend here to avoid mulitple texture lookups.
    // We're doing the same blend according to:
    // glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA)
    // glBlendEquationsSeparate(GL_ADD);
    // This is what is beind done in the query rendering, but if that
    // were to ever change, we'd have to change that here as well.
    // We should look at ways of exposing all those options as subroutines.
    // NOTE: the colors in rgbaArraySampler should be premultiplied
    // so the above blend funcs/equations work appropriately

#if doMultiSample == 1
    srcColor = texelFetch(rgbaArraySampler[gl_SampleID], ivec3(gl_FragCoord.xy, i), 0);
#else
    srcColor = texelFetch(rgbaArraySampler, ivec3(gl_FragCoord.xy, i), 0);
#endif

    if (srcColor.a > 0.0) {
      if (idIdx < 0) {
        idIdx = i;
      }
      dstColor = vec4(dstFactor * srcColor.rgb + dstColor.rgb, dstFactor * srcColor.a + dstColor.a);
      dstFactor *= 1.0 - srcColor.a;

      if (dstFactor <= 0.0) {
        break;
      }
    }

    --i;
  }

  if (passIdx > 0 && idIdx < 0) {
    discard;
  }

  if (idArraySize > 0) {
    primitiveId1A = texelFetch(id1AArraySampler, ivec3(gl_FragCoord.xy, idIdx), 0).r;
    if (idBArraySize > 0) {
      primitiveId1B = texelFetch(id1BArraySampler, ivec3(gl_FragCoord.xy, idIdx), 0).r;
    }
    primitiveTableId = texelFetch(id2ArraySampler, ivec3(gl_FragCoord.xy, idIdx), 0).r;
    idA = primitiveId1A;
    idB = primitiveId1B;
    tableId = primitiveTableId;
  }

  color = dstColor;
}

subroutine(compositeFunc) void compositeAccumulatorIds() {
  uint primitiveIdA = 0;
  uint primitiveIdB = 0;
  int primitiveTableId = 0;
  int i=0;
  while (i < idArraySize) {
    primitiveIdA = texelFetch(id1AArraySampler, ivec3(gl_FragCoord.xy, i), 0).r;
    if (i < idBArraySize) {
      primitiveIdB = texelFetch(id1BArraySampler, ivec3(gl_FragCoord.xy, i), 0).r;
    }
    primitiveTableId = texelFetch(id2ArraySampler, ivec3(gl_FragCoord.xy, i), 0).r;

    if (primitiveIdA > 0 || primitiveIdB > 0) {
      break;
    }
    ++i;
  }

  if (passIdx > 0 && primitiveIdA == 0 && primitiveIdB == 0) {
    discard;
  }

  idA = primitiveIdA;
  idB = primitiveIdB;
  tableId = primitiveTableId;
}

void main() {
  Compositor();
};

    )glsl";

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_EGLMULTIGPUCOMPOSITEFRAG_H_
