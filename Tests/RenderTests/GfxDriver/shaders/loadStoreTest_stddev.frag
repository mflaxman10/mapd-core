layout(r32ui) uniform restrict readonly uimage2D pixelCounter;
layout(r32ui) uniform coherent restrict uimage2D extents;

void main() {
  uint count = imageLoad(pixelCounter, ivec2(gl_FragCoord.xy)).r;
  if (count > 0) {
    float mean = float(imageLoad(extents, ivec2(2, 0)).r) /
                 float(imageLoad(extents, ivec2(3, 0)).r);
    float sqrDiff = pow(float(count) - mean, 2.0);
    uint roundSqrDiff = uint(round(sqrDiff));
    imageAtomicAdd(extents, ivec2(4, 0), roundSqrDiff);
  }
}
