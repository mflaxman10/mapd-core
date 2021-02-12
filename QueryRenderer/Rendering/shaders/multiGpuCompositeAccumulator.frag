
layout(location = 0) out vec4 color;

layout(r32ui) uniform coherent restrict readonly uimage2DArray accumulationCopyTxArray;
layout(r32ui) uniform coherent restrict uimage2DArray inTxArrayPixelCounter;

layout(std140) uniform MULTI_GPU_COMPOSITE_ACCUMULATOR_FRAG_UBO_TYPE {
  int numAccumTextures;
};

void main() {
  uint cnt;
  for (uint i=0; i<numAccumTextures; ++i) {
    cnt = imageLoad(accumulationCopyTxArray, ivec3(gl_FragCoord.xy, i)).r;

    imageAtomicAdd(inTxArrayPixelCounter, ivec3(gl_FragCoord.xy, i), cnt);
  }
  color = vec4(0,0,0,0);
}
