layout(r32ui) uniform restrict readonly uimage2DArray inTxArrayPixelCounter;

layout(std430) buffer EXTENTS_SSBO {
  uint64_t totalNonZeroCount;
  uint64_t totalSqrDiff;
  uint32_t minCount;
  uint32_t maxCount;
  uint32_t numNonZeroCount;
} extents;

void main() {
  uint32_t count = imageLoad(inTxArrayPixelCounter, ivec3(gl_FragCoord.xy, 0)).r;
  if (count > 0u) {
    atomicMin(extents.minCount, count);
    atomicMax(extents.maxCount, count);
    atomicAdd(extents.totalNonZeroCount, uint64_t(count));
    atomicAdd(extents.numNonZeroCount, 1u);
  }
}
