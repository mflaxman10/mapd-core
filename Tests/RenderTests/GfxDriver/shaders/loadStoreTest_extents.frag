layout(r32ui) uniform restrict readonly uimage2D pixelCounter;
layout(r32ui) uniform coherent restrict uimage2D extents;

void main() {
  uint count = imageLoad(pixelCounter, ivec2(gl_FragCoord.xy)).r;
  if (count > 0) {
    imageAtomicMin(extents, ivec2(0, 0), count);
    imageAtomicMax(extents, ivec2(1, 0), count);
    imageAtomicAdd(extents, ivec2(2, 0), count);
    imageAtomicAdd(extents, ivec2(3, 0), 1);
  }
}
