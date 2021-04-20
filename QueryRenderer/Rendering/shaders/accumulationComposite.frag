layout(r32ui) uniform restrict readonly uimage2DArray srcAccumTxArray;
layout(r32ui) uniform restrict coherent uimage2DArray inTxArrayPixelCounter;

#if IS_OPENGL_DRIVER == 1
layout(std140) uniform ACCUMULATION_COMPOSITE_PUSH_CONSTANTS {
#else // IS_OPENGL_DRIVER
layout(push_constant) uniform ACCUMULATION_COMPOSITE_PUSH_CONSTANTS {
#endif // IS_OPENGL_DRIVER
  int numAccumTextures;
} pushConstants;

void main() {
  for (int i = 0; i < pushConstants.numAccumTextures; ++i) {
    uint cnt = imageLoad(srcAccumTxArray, ivec3(gl_FragCoord.xy, i)).r;
    imageAtomicAdd(inTxArrayPixelCounter, ivec3(gl_FragCoord.xy, i), cnt);
  }
}
