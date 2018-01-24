#ifndef ACCUMULATORTX_FINDSTDDEV_H_
#define ACCUMULATORTX_FINDSTDDEV_H_

#include <string>

namespace QueryRenderer {
// NOTE(adb): Replacing subroutines with two separate shaders due to Intel compatibility issues. Specifically, Intel
// GLSL compiler seems to over-aggressively optimize resulting in `getAccumulatedCnt` always returning 0 when using
// subroutines.
struct AccumulatorTx_FindStdDev_frag {
  static const std::string single_val_fcns;
  static const std::string array_fcns;
  static const std::string main;

  static std::string get(const bool isArray) {
    if (isArray) {
      return array_fcns + main;
    } else {
      return single_val_fcns + main;
    }
  }
};

const std::string AccumulatorTx_FindStdDev_frag::single_val_fcns = R"glsl(
// FRAGMENT SHADER
#version 450 core

layout(location = 0) out vec4 color;

layout(r32ui, binding=0) uniform coherent uimage2D inExtents;

// NOTE: this should only be called in the density accumulation
// case, and thus there should only be 1 counter texture
uniform usampler2D inTxPixelCounter;

uint getAccumulatedCnt() {
 return texelFetch(inTxPixelCounter, ivec2(gl_FragCoord.xy), 0).r;
}
)glsl";

const std::string AccumulatorTx_FindStdDev_frag::array_fcns = R"glsl(
// FRAGMENT SHADER
#version 450 core

layout(location = 0) out vec4 color;

layout(r32ui, binding=0) uniform coherent uimage2D inExtents;

// NOTE: this should only be called in the density accumulation
// case, and thus there should only be 1 counter texture
uniform usampler2DArray inTxArrayPixelCounter;

uint getAccumulatedCnt() {
 return texelFetch(inTxArrayPixelCounter, ivec3(gl_FragCoord.xy, 0), 0).r;
}
)glsl";

const std::string AccumulatorTx_FindStdDev_frag::main = R"glsl(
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
