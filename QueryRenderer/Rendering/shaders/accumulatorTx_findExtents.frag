void main() {
  uint cnt = getAccumulatedCnt();
  if (cnt > 0) {
    imageAtomicMin(inExtents, ivec2(0, 0), cnt);
    imageAtomicMax(inExtents, ivec2(1, 0), cnt);
    imageAtomicAdd(inExtents, ivec2(2, 0), cnt);
    imageAtomicAdd(inExtents, ivec2(3, 0), 1);
  }

  color = vec4(0, 0, 0, 0);
}
