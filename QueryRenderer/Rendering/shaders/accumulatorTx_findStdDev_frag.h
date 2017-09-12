#ifndef ACCUMULATORTX_FINDSTDDEV_H_
#define ACCUMULATORTX_FINDSTDDEV_H_

#include <string>

namespace QueryRenderer {
struct AccumulatorTx_FindStdDev_frag {
  static const std::string source;
};

const std::string AccumulatorTx_FindStdDev_frag::source = R"glsl(
// FRAGMENT SHADER
#version 450 core

layout(location = 0) out vec4 color;

layout(r32ui, binding=0) uniform coherent uimage2D inExtents;

// NOTE: this should only be called in the density accumulation
// case, and thus there should only be 1 counter texture
uniform usampler2D inTxPixelCounter;
uniform usampler2DArray inTxArrayPixelCounter;

subroutine uint GetAccumulatedCnt();
subroutine uniform GetAccumulatedCnt getAccumulatedCnt;
subroutine(GetAccumulatedCnt) uint getTxAccumulatedCnt() {
 return texelFetch(inTxPixelCounter, ivec2(gl_FragCoord.xy), 0).r;
}

subroutine(GetAccumulatedCnt) uint getTxArrayAccumulatedCnt() {
 return texelFetch(inTxArrayPixelCounter, ivec3(gl_FragCoord.xy, 0), 0).r;
}

void main() {
  uint cnt = getAccumulatedCnt();
  if (cnt > 0) {
    // NOTE: float conversions can be much faster than doubles, so there's a tradeoff between speed and accuracy here
    float mean = float(imageLoad(inExtents, ivec2(2, 0)).r) / float(imageLoad(inExtents, ivec2(3, 0)).r);

    // NOTE: the following code rounds the double off. I'm hoping the error introduced will be reasonable enough to
    // calculate
    // the std dev in density accumulations. The use case suggests it doesn't have to be exact.
    float sqrDiff = pow(float(cnt) - mean, 2.0);
    uint roundSqrDiff = uint(round(sqrDiff));
    imageAtomicAdd(inExtents, ivec2(4, 0), roundSqrDiff);
  }

  color = vec4(0,0,0,0);
}
)glsl";

}  // namespace QueryRenderer

#endif  // ACCUMULATORTX_FINDSTDDEV_H_
