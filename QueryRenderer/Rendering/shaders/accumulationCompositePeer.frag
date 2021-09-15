layout(r32ui) uniform restrict readonly uimage2D srcAccumTx;
layout(r32ui) uniform restrict coherent uimage2DArray inTxArrayPixelCounter;

#if IS_OPENGL_DRIVER == 1
layout(std140) uniform ACCUMULATION_COMPOSITE_PUSH_CONSTANTS {
#else // IS_OPENGL_DRIVER
layout(push_constant) uniform ACCUMULATION_COMPOSITE_PUSH_CONSTANTS {
#endif // IS_OPENGL_DRIVER
  int layerIndex;
} pushConstants;

void main() {
  uint cnt = imageLoad(srcAccumTx, ivec2(gl_FragCoord.xy)).r;
  int32_t layer_index = pushConstants.layerIndex;
  imageAtomicAdd(inTxArrayPixelCounter, ivec3(gl_FragCoord.xy, layer_index), cnt);
}
