layout(location = 0) out vec4 color;

layout(r32ui) uniform coherent uimage2D inExtents;

// NOTE: this should only be called in the density accumulation
// case, and thus there should only be 1 counter texture
uniform usampler2DArray inTxArrayPixelCounter;

void main() {
  uint cnt = texelFetch(inTxArrayPixelCounter, ivec3(gl_FragCoord.xy, 0), 0).r;
  if (cnt > 0) {
    // NOTE: float conversions can be much faster than doubles, so there's a tradeoff
    // between speed and accuracy here
    // TODO(scb): profile and verify that the tradeoff is worth it
    float mean = float(imageLoad(inExtents, ivec2(2, 0)).r) /
                 float(imageLoad(inExtents, ivec2(3, 0)).r);

    // NOTE: the following code rounds the double off. I'm hoping the error introduced
    // will be reasonable enough to calculate the std dev in density accumulations. The
    // use case suggests it doesn't have to be exact.
    float sqrDiff = pow(float(cnt) - mean, 2.0);
    uint roundSqrDiff = uint(round(sqrDiff));
    imageAtomicAdd(inExtents, ivec2(4, 0), roundSqrDiff);
  }

  color = vec4(0, 0, 0, 0);
}
