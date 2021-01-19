layout(location = 0) out vec4 color;

layout(r32ui) uniform coherent uimage2D inExtents;

// NOTE: this should only be called in the density accumulation
// case, and thus there should only be 1 counter texture
uniform usampler2DArray inTxArrayPixelCounter;

void main() {
  uint cnt = texelFetch(inTxArrayPixelCounter, ivec3(gl_FragCoord.xy, 0), 0).r;
  if (cnt > 0) {
    imageAtomicMin(inExtents, ivec2(0, 0), cnt);
    imageAtomicMax(inExtents, ivec2(1, 0), cnt);
    imageAtomicAdd(inExtents, ivec2(2, 0), cnt);
    imageAtomicAdd(inExtents, ivec2(3, 0), 1);
  }

  color = vec4(0, 0, 0, 0);
}
