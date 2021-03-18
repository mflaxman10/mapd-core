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
    double mean = double(extents.totalNonZeroCount) / double(extents.numNonZeroCount);
    double diff = double(count) - mean;
    uint64_t roundSqrDiff = uint64_t(round(diff * diff));
    atomicAdd(extents.totalSqrDiff, roundSqrDiff);
  }
}
