// FRAGMENT SHADER
#version 450 core

layout(location = 0) out vec4 color;

uniform usampler2DArray accumulatorSampler;
layout(r32ui, binding=0) uniform coherent uimage2DArray inTxPixelCounter;

layout(std140) uniform MULTI_GPU_COMPOSITE_ACCUMULATOR_FRAG_UBO_TYPE {
  int numAccumTextures;
};

void main() {
  uint cnt;
  for (uint i=0; i<numAccumTextures; ++i) {
    cnt = texelFetch(accumulatorSampler, ivec3(gl_FragCoord.xy, i), 0).r;

    imageAtomicAdd(inTxPixelCounter, ivec3(gl_FragCoord.xy, i), cnt);
  }
  color = vec4(0,0,0,0);
}
