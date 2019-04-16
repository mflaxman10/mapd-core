// FRAGMENT SHADER
#version 450 core

layout(location = 0) out vec4 color;

layout(r32ui, binding = 0) uniform coherent uimage2D inExtents;

// NOTE: this should only be called in the density accumulation
// case, and thus there should only be 1 counter texture
uniform usampler2DArray inTxArrayPixelCounter;

uint getAccumulatedCnt() {
  return texelFetch(inTxArrayPixelCounter, ivec3(gl_FragCoord.xy, 0), 0).r;
}
